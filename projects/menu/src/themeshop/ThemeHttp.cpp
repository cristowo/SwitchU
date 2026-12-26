#include "ThemeHttp.hpp"

#include "core/DebugLog.hpp"

#include <curl/curl.h>
#include <curlpp/Easy.hpp>
#include <curlpp/Exception.hpp>
#include <curlpp/Infos.hpp>
#include <curlpp/Options.hpp>
#include <curlpp/cURLpp.hpp>
#include <switch.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {

std::mutex g_themeHttpMutex;
bool g_nifmInitialized = false;
bool g_socketInitialized = false;
bool g_curlInitialized = false;

// DNS answers and open connections shared by every request. Requests are
// serialized by g_themeHttpMutex, so the share needs no lock callbacks. Art
// downloads hit the same two hosts back to back; without this each one paid a
// fresh DNS lookup and TLS handshake.
CURLSH* g_share = nullptr;

constexpr int kRequestAttemptCount = 3;

// getMany's, with connections of its own that stay open between calls.
CURLM* g_multi = nullptr;
constexpr long kConnectionsAtOnce = 5;
std::set<std::string> g_answeredHosts; // this session

// The console's DNS sometimes does not answer (seen with cdn2.steamgriddb.com:
// nine seconds, then "Couldn't resolve host"), and the SteamGridDB previews
// stayed empty. The last address a host worked at is kept on the SD and
// tried when its name does not resolve. Under g_themeHttpMutex.
constexpr const char* kHostCachePath = "sdmc:/config/SwitchU/cache/hosts.txt";
std::map<std::string, std::string> g_hostIps;
bool g_hostIpsLoaded = false;

void loadHostIpsLocked() {
    if (g_hostIpsLoaded)
        return;
    g_hostIpsLoaded = true;
    std::ifstream in(kHostCachePath);
    std::string host, ip;
    while (in >> host >> ip)
        g_hostIps[host] = ip;
}

// Names that did not resolve this session go straight to an address next time
// instead of paying the DNS timeout again for every thumbnail.
std::set<std::string> g_unresolvedHosts;

// "a.b.example.com" -> "example.com".
std::string siteOf(const std::string& host) {
    const auto last = host.rfind('.');
    if (last == std::string::npos || last == 0)
        return host;
    const auto prev = host.rfind('.', last - 1);
    return prev == std::string::npos ? host : host.substr(prev + 1);
}

// The host's own last address, else one a sibling name of the same site was
// reached at: cdn2.steamgriddb.com never resolves on some networks (port 53
// filtered), but it is served by the same Cloudflare addresses as www.
// ponytail: sibling guess holds for one-CDN sites; a real DoH lookup if not.
const std::string* knownAddressLocked(const std::string& host) {
    loadHostIpsLocked();
    if (const auto it = g_hostIps.find(host); it != g_hostIps.end())
        return &it->second;
    const std::string site = siteOf(host);
    for (const auto& [other, ip] : g_hostIps)
        if (siteOf(other) == site)
            return &ip;
    return nullptr;
}

void saveHostIpsLocked() {
    std::ofstream out(kHostCachePath, std::ios::trunc);
    for (const auto& [host, ip] : g_hostIps)
        out << host << ' ' << ip << '\n';
}

// "https://host:port/path" -> host and port.
bool splitHost(const std::string& url, std::string& host, int& port) {
    const auto scheme = url.find("://");
    if (scheme == std::string::npos)
        return false;
    port = url.compare(0, scheme, "http") == 0 ? 80 : 443;
    const auto start = scheme + 3;
    const auto end = url.find_first_of("/?#", start);
    host = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (const auto colon = host.rfind(':'); colon != std::string::npos) {
        port = std::atoi(host.c_str() + colon + 1);
        host.resize(colon);
    }
    return !host.empty();
}

bool isResolveFailure(const std::string& error) {
    return error.find("resolve host") != std::string::npos;
}

std::string resultToString(Result rc) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%08X", (unsigned int)rc);
    return buf;
}

bool runtimeInitializedLocked() {
    return g_nifmInitialized && g_socketInitialized && g_curlInitialized;
}

void shutdownRuntimeLocked() {
    if (g_multi) {
        curl_multi_cleanup(g_multi);
        g_multi = nullptr;
    }
    if (g_share) {
        curl_share_cleanup(g_share);
        g_share = nullptr;
    }
    if (g_curlInitialized) {
        curl_global_cleanup();
        g_curlInitialized = false;
    }
    if (g_socketInitialized) {
        socketExit();
        g_socketInitialized = false;
    }
    if (g_nifmInitialized) {
        nifmExit();
        g_nifmInitialized = false;
    }
}

bool initializeRuntimeLocked() {
    if (runtimeInitializedLocked())
        return true;

    if (!g_nifmInitialized) {
        Result rc = nifmInitialize(NifmServiceType_User);
        if (R_FAILED(rc)) {
            DebugLog::log("[themeshop] nifmInitialize failed: %s", resultToString(rc).c_str());
            shutdownRuntimeLocked();
            return false;
        }
        g_nifmInitialized = true;
    }

    if (!g_socketInitialized) {
        Result rc = socketInitializeDefault();
        if (R_FAILED(rc)) {
            DebugLog::log("[themeshop] socketInitializeDefault failed: %s", resultToString(rc).c_str());
            shutdownRuntimeLocked();
            return false;
        }
        g_socketInitialized = true;
    }

    if (!g_curlInitialized) {
        CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (rc != CURLE_OK) {
            DebugLog::log("[themeshop] curl_global_init failed: %s", curl_easy_strerror(rc));
            shutdownRuntimeLocked();
            return false;
        }
        g_curlInitialized = true;
    }

    if (!g_share) {
        g_share = curl_share_init();
        if (g_share) {
            curl_share_setopt(g_share, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
            curl_share_setopt(g_share, CURLSHOPT_SHARE, CURL_LOCK_DATA_CONNECT);
        }
    }

    DebugLog::log("[themeshop] http runtime ready");
    return true;
}

void ensureInternetConnectionReady(const std::string& url) {
    NifmInternetConnectionStatus status = NifmInternetConnectionStatus_ConnectingUnknown1;
    u32 strength = 0;
    Result rc = nifmGetInternetConnectionStatus(nullptr, &strength, &status);
    if (R_FAILED(rc)) {
        throw std::runtime_error("nifmGetInternetConnectionStatus failed: " + resultToString(rc));
    }
    if (status != NifmInternetConnectionStatus_Connected) {
        throw std::runtime_error("Internet connection is not ready for " + url);
    }
}

bool isAbortRequested(const themeshop::http::AbortCheck& shouldAbort) {
    return shouldAbort && shouldAbort();
}

void configureRequest(curlpp::Easy& request,
                      const std::string& url,
                      std::ostringstream& response,
                      const std::list<std::string>& headers,
                      const themeshop::http::ProgressCallback& onProgress = {},
                      const themeshop::http::AbortCheck& shouldAbort = {}) {
    request.setOpt<curlpp::options::Url>(url);
    if (g_share)
        curl_easy_setopt(request.getHandle(), CURLOPT_SHARE, g_share);
    request.setOpt<curlpp::options::FollowLocation>(true);
    request.setOpt<curlpp::options::NoSignal>(true);
    request.setOpt<curlpp::options::ConnectTimeout>(12L);
    request.setOpt<curlpp::options::Timeout>(30L);
    request.setOpt<curlpp::options::IpResolve>((long)CURL_IPRESOLVE_V4);
    request.setOpt<curlpp::options::UserAgent>(std::string("SwitchU/") + SWITCHU_VERSION);
    if (!headers.empty()) {
        request.setOpt<curlpp::options::HttpHeader>(headers);
    }
    request.setOpt<curlpp::options::WriteStream>(&response);
    if (onProgress || shouldAbort) {
        request.setOpt<curlpp::options::NoProgress>(false);
        request.setOpt<curlpp::options::ProgressFunction>(
            [onProgress, shouldAbort](double downloadTotal, double downloaded, double, double) {
                if (isAbortRequested(shouldAbort))
                    return 1; // Non-zero aborts the curl transfer immediately.
                if (onProgress) {
                    onProgress(downloaded > 0.0 ? static_cast<std::uint64_t>(downloaded) : 0,
                               downloadTotal > 0.0 ? static_cast<std::uint64_t>(downloadTotal) : 0);
                }
                return 0;
            });
    }
}

std::vector<std::uint8_t> performRequestBytes(const std::string& url,
                                              const std::list<std::string>& headers,
                                              const themeshop::http::ProgressCallback& onProgress,
                                              const themeshop::http::AbortCheck& shouldAbort,
                                              bool useKnownAddress = false) {
    if (isAbortRequested(shouldAbort))
        throw std::runtime_error("Cancelled");

    std::ostringstream response;
    curlpp::Easy request;
    configureRequest(request, url, response, headers, onProgress, shouldAbort);
    std::string host;
    int port = 443;
    const bool haveHost = splitHost(url, host, port);
    struct ResolveList {
        curl_slist* list = nullptr;
        ~ResolveList() { if (list) curl_slist_free_all(list); }
    } resolve;
    if (haveHost && (useKnownAddress || g_unresolvedHosts.count(host))) {
        if (const std::string* known = knownAddressLocked(host)) {
            const std::string entry = host + ":" + std::to_string(port) + ":" + *known;
            resolve.list = curl_slist_append(nullptr, entry.c_str());
            curl_easy_setopt(request.getHandle(), CURLOPT_RESOLVE, resolve.list);
            if (g_unresolvedHosts.insert(host).second || useKnownAddress)
                DebugLog::log("[themeshop] %s: name did not resolve, trying %s",
                              host.c_str(), known->c_str());
        }
    }
    try {
        request.perform();
    } catch (const curlpp::LibcurlRuntimeError& ex) {
        if (isAbortRequested(shouldAbort))
            throw std::runtime_error("Cancelled");
        const char* detail = ex.what();
        std::string msg = "HTTPS failed";
        if (detail && detail[0] != '\0') {
            msg += ": ";
            msg += detail;
        } else {
            msg += ": ";
            msg += curl_easy_strerror(ex.whatCode());
        }
        throw std::runtime_error(msg);
    } catch (const std::exception& ex) {
        if (isAbortRequested(shouldAbort))
            throw std::runtime_error("Cancelled");
        const char* detail = ex.what();
        if (detail && detail[0] != '\0')
            throw std::runtime_error(detail);
        throw std::runtime_error("HTTPS request failed");
    } catch (...) {
        if (isAbortRequested(shouldAbort))
            throw std::runtime_error("Cancelled");
        throw std::runtime_error("HTTPS request failed");
    }

    if (isAbortRequested(shouldAbort))
        throw std::runtime_error("Cancelled");

    if (haveHost) {
        char* ip = nullptr;
        if (curl_easy_getinfo(request.getHandle(), CURLINFO_PRIMARY_IP, &ip) == CURLE_OK &&
            ip && ip[0] != '\0') {
            loadHostIpsLocked();
            g_answeredHosts.insert(host);
            auto& known = g_hostIps[host];
            if (known != ip) {
                known = ip;
                saveHostIpsLocked();
            }
        }
    }

    long statusCode = curlpp::infos::ResponseCode::get(request);
    std::string body = response.str();
    if (statusCode < 200 || statusCode >= 300) {
        std::string detail = body.substr(0, 240);
        std::replace(detail.begin(), detail.end(), '\n', ' ');
        std::replace(detail.begin(), detail.end(), '\r', ' ');
        throw std::runtime_error("HTTP error " + std::to_string(statusCode)
                                 + (detail.empty() ? std::string() : ": " + detail));
    }

    return std::vector<std::uint8_t>(body.begin(), body.end());
}

std::vector<std::uint8_t> performBytesLocked(const std::string& url,
                                             const std::list<std::string>& headers,
                                             const themeshop::http::ProgressCallback& onProgress = {},
                                             const themeshop::http::AbortCheck& shouldAbort = {}) {
    std::string lastError = "Theme Shop HTTP request failed";
    bool nameFailed = false;
    for (int attempt = 1; attempt <= kRequestAttemptCount; ++attempt) {
        if (isAbortRequested(shouldAbort))
            throw std::runtime_error("Cancelled");
        try {
            if (!initializeRuntimeLocked()) {
                throw std::runtime_error("Theme Shop HTTP runtime is unavailable");
            }

            ensureInternetConnectionReady(url);
            auto bytes = performRequestBytes(url, headers, onProgress, shouldAbort, nameFailed);
            if (attempt > 1) {
                DebugLog::log("[themeshop] request recovered on retry %d: %s", attempt, url.c_str());
            }
            return bytes;
        } catch (const std::exception& ex) {
            lastError = ex.what() ? ex.what() : "";
            if (lastError.empty())
                lastError = "HTTPS request failed";
            if (lastError == "Cancelled" || isAbortRequested(shouldAbort))
                throw std::runtime_error("Cancelled");
            DebugLog::log("[themeshop] request failed (%d/%d): %s -> %s",
                          attempt,
                          kRequestAttemptCount,
                          url.c_str(),
                          lastError.c_str());
        } catch (...) {
            if (isAbortRequested(shouldAbort))
                throw std::runtime_error("Cancelled");
            lastError = "Unknown HTTP error";
            DebugLog::log("[themeshop] request failed (%d/%d): %s -> unknown error",
                          attempt,
                          kRequestAttemptCount,
                          url.c_str());
        }

        if (attempt < kRequestAttemptCount) {
            if (isResolveFailure(lastError)) {
                // The network is fine; the name did not resolve. Starting the
                // sockets over again changed nothing: wait, and go by address.
                nameFailed = true;
                svcSleepThread(800'000'000LL * attempt);
            } else {
                shutdownRuntimeLocked();
            }
        }
    }

    throw std::runtime_error(lastError);
}

struct Transfer {
    std::ostringstream body;
    curl_slist* address = nullptr;
    curlpp::Easy request;
    ~Transfer() {
        curl_multi_remove_handle(g_multi, request.getHandle());
        if (address) curl_slist_free_all(address);
    }
};

void performManyLocked(const std::vector<std::string>& urls,
                       const std::function<void(std::size_t, std::vector<std::uint8_t>)>& onDone,
                       const std::function<bool(std::size_t)>& cancelled) {
    // One by one, with its retries. False when it did not arrive.
    const auto alone = [&](std::size_t i) {
        std::vector<std::uint8_t> bytes;
        try {
            bytes = performBytesLocked(urls[i], {}, {}, [&]() { return cancelled(i); });
        } catch (const std::exception&) {
        }
        const bool arrived = !bytes.empty();
        if (!cancelled(i)) onDone(i, std::move(bytes));
        return arrived;
    };
    // The first of a host goes alone: it finds the address (its name may not
    // resolve) the others then take. Without an answer, they would get none.
    std::string host;
    int port = 443;
    std::size_t from = 0;
    while (from < urls.size() && splitHost(urls[from], host, port) && !g_answeredHosts.count(host)) {
        if (!cancelled(from) && !alone(from) && !g_answeredHosts.count(host) && !cancelled(from)) {
            while (++from < urls.size())
                if (!cancelled(from)) onDone(from, {});
            return;
        }
        ++from;
    }
    if (from == urls.size() || !initializeRuntimeLocked()) {
        for (; from < urls.size(); ++from)
            if (!cancelled(from)) onDone(from, {});
        return;
    }
    if (!g_multi) {
        g_multi = curl_multi_init();
        curl_multi_setopt(g_multi, CURLMOPT_MAX_HOST_CONNECTIONS, kConnectionsAtOnce);
        curl_multi_setopt(g_multi, CURLMOPT_MAXCONNECTS, kConnectionsAtOnce);
    }
    std::vector<std::unique_ptr<Transfer>> transfers(urls.size());
    std::vector<std::pair<std::size_t, bool>> again; // and whether the server answered
    std::size_t left = 0;
    for (std::size_t i = from; i < urls.size(); ++i) {
        if (cancelled(i)) continue;
        transfers[i] = std::make_unique<Transfer>();
        CURL* handle = transfers[i]->request.getHandle();
        configureRequest(transfers[i]->request, urls[i], transfers[i]->body, {});
        curl_easy_setopt(handle, CURLOPT_SHARE, nullptr);
        if (splitHost(urls[i], host, port))
            if (const std::string* known = knownAddressLocked(host)) {
                transfers[i]->address = curl_slist_append(
                    nullptr, (host + ":" + std::to_string(port) + ":" + *known).c_str());
                curl_easy_setopt(handle, CURLOPT_RESOLVE, transfers[i]->address);
            }
        curl_multi_add_handle(g_multi, handle);
        ++left;
    }
    while (left > 0) {
        int running = 0, queued = 0;
        const CURLMcode state = curl_multi_perform(g_multi, &running);
        while (const CURLMsg* message = curl_multi_info_read(g_multi, &queued)) {
            if (message->msg != CURLMSG_DONE) continue;
            const CURLcode result = message->data.result;
            const auto at = std::find_if(transfers.begin(), transfers.end(), [message](const auto& t) {
                return t && t->request.getHandle() == message->easy_handle;
            });
            if (at == transfers.end()) continue;
            const auto i = static_cast<std::size_t>(at - transfers.begin());
            long status = 0;
            curl_easy_getinfo(message->easy_handle, CURLINFO_RESPONSE_CODE, &status);
            const std::string body = (*at)->body.str();
            at->reset();
            --left;
            if (cancelled(i)) continue;
            if (result == CURLE_OK && status >= 200 && status < 300) {
                onDone(i, {body.begin(), body.end()});
                continue;
            }
            DebugLog::log("[themeshop] one of several failed: %s -> %s, HTTP %ld", urls[i].c_str(),
                          curl_easy_strerror(result), status);
            if (result != CURLE_OK || status == 429 || status >= 500) again.emplace_back(i, result == CURLE_OK);
            else onDone(i, {});
        }
        for (std::size_t i = from; i < transfers.size(); ++i)
            if (transfers[i] && (state != CURLM_OK || cancelled(i))) {
                if (!cancelled(i)) again.emplace_back(i, false);
                transfers[i].reset();
                --left;
            }
        if (left > 0) curl_multi_poll(g_multi, nullptr, 0, 50, nullptr);
    }
    bool reached = true;
    for (const auto& [i, answered] : again) {
        if (cancelled(i)) continue;
        if (reached) reached = alone(i) || answered;
        else onDone(i, {});
    }
}

std::string extractHttpDateHeader(const std::string& headerBlock) {
    // curl header callback delivers one header line at a time or a buffer; we
    // accumulate full blocks and scan case-insensitively for "Date:".
    std::string lower = headerBlock;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    constexpr const char* kKey = "date:";
    const auto pos = lower.find(kKey);
    if (pos == std::string::npos)
        return {};
    std::size_t start = pos + 5;
    while (start < headerBlock.size()
           && (headerBlock[start] == ' ' || headerBlock[start] == '\t'))
        ++start;
    std::size_t end = start;
    while (end < headerBlock.size()
           && headerBlock[end] != '\r' && headerBlock[end] != '\n')
        ++end;
    while (end > start && (headerBlock[end - 1] == ' ' || headerBlock[end - 1] == '\t'))
        --end;
    return headerBlock.substr(start, end - start);
}

std::uint64_t performUtcUnixTimeRequest(const std::string& url,
                                        const themeshop::http::AbortCheck& shouldAbort) {
    if (isAbortRequested(shouldAbort))
        throw std::runtime_error("Cancelled");

    std::string headerAccum;
    std::ostringstream body;
    curlpp::Easy request;
    request.setOpt<curlpp::options::Url>(url);
    request.setOpt<curlpp::options::NoBody>(true); // HEAD
    request.setOpt<curlpp::options::FollowLocation>(true);
    request.setOpt<curlpp::options::NoSignal>(true);
    request.setOpt<curlpp::options::ConnectTimeout>(12L);
    request.setOpt<curlpp::options::Timeout>(20L);
    request.setOpt<curlpp::options::IpResolve>((long)CURL_IPRESOLVE_V4);
    request.setOpt<curlpp::options::UserAgent>(std::string("SwitchU/") + SWITCHU_VERSION);
    // Clock may be years off; cert validity checks then fail. This endpoint is
    // only used to read the Date header for bootstrapping the console clock.
    request.setOpt<curlpp::options::SslVerifyPeer>(false);
    request.setOpt<curlpp::options::SslVerifyHost>(0L);
    request.setOpt<curlpp::options::WriteStream>(&body);
    request.setOpt<curlpp::options::HeaderFunction>(
        [&headerAccum, &shouldAbort](char* ptr, size_t size, size_t nmemb) -> size_t {
            if (isAbortRequested(shouldAbort))
                return 0; // abort
            const size_t total = size * nmemb;
            headerAccum.append(ptr, total);
            return total;
        });

    try {
        request.perform();
    } catch (...) {
        if (isAbortRequested(shouldAbort))
            throw std::runtime_error("Cancelled");
        throw;
    }
    if (isAbortRequested(shouldAbort))
        throw std::runtime_error("Cancelled");

    const std::string dateValue = extractHttpDateHeader(headerAccum);
    if (dateValue.empty())
        throw std::runtime_error("No Date header from " + url);

    const time_t parsed = curl_getdate(dateValue.c_str(), nullptr);
    if (parsed < 0)
        throw std::runtime_error("Could not parse Date header: " + dateValue);

    // Sanity: reject absurd results (before 2020 / after ~2100).
    constexpr time_t kMin = 1577836800;  // 2020-01-01 UTC
    constexpr time_t kMax = 4102444800;  // 2100-01-01 UTC
    if (parsed < kMin || parsed > kMax)
        throw std::runtime_error("Date header out of range: " + dateValue);

    DebugLog::log("[themeshop] clock sync Date '%s' -> %lld from %s",
                  dateValue.c_str(),
                  static_cast<long long>(parsed),
                  url.c_str());
    return static_cast<std::uint64_t>(parsed);
}

std::uint64_t performUtcUnixTime(const themeshop::http::AbortCheck& shouldAbort) {
    static const char* kUrls[] = {
        "https://www.cloudflare.com/",
        "https://www.google.com/",
        "https://1.1.1.1/",
    };

    std::lock_guard<std::mutex> lk(g_themeHttpMutex);
    std::string lastError = "Clock sync request failed";

    for (const char* url : kUrls) {
        for (int attempt = 1; attempt <= kRequestAttemptCount; ++attempt) {
            if (isAbortRequested(shouldAbort))
                throw std::runtime_error("Cancelled");
            try {
                if (!initializeRuntimeLocked())
                    throw std::runtime_error("Theme Shop HTTP runtime is unavailable");
                ensureInternetConnectionReady(url);
                return performUtcUnixTimeRequest(url, shouldAbort);
            } catch (const std::exception& ex) {
                lastError = ex.what();
                if (lastError == "Cancelled" || isAbortRequested(shouldAbort))
                    throw std::runtime_error("Cancelled");
                DebugLog::log("[themeshop] clock sync failed (%d/%d): %s -> %s",
                              attempt, kRequestAttemptCount, url, ex.what());
            } catch (...) {
                if (isAbortRequested(shouldAbort))
                    throw std::runtime_error("Cancelled");
                lastError = "Unknown clock sync error";
                DebugLog::log("[themeshop] clock sync failed (%d/%d): %s -> unknown error",
                              attempt, kRequestAttemptCount, url);
            }
            if (attempt < kRequestAttemptCount)
                shutdownRuntimeLocked();
        }
    }

    throw std::runtime_error(lastError);
}

} // namespace

namespace themeshop::http {

bool initialize() {
    std::lock_guard<std::mutex> lk(g_themeHttpMutex);
    return initializeRuntimeLocked();
}

void shutdown() {
    std::lock_guard<std::mutex> lk(g_themeHttpMutex);
    shutdownRuntimeLocked();
}

bool isInitialized() {
    std::lock_guard<std::mutex> lk(g_themeHttpMutex);
    return runtimeInitializedLocked();
}

bool isInternetReadyForHttp() {
    const std::unique_lock<std::mutex> lk(g_themeHttpMutex, std::try_to_lock);
    if (!lk || !initializeRuntimeLocked())
        return false;

    NifmInternetConnectionStatus status = NifmInternetConnectionStatus_ConnectingUnknown1;
    u32 strength = 0;
    const Result rc = nifmGetInternetConnectionStatus(nullptr, &strength, &status);
    if (R_FAILED(rc)) {
        DebugLog::log("[themeshop] isInternetReady nifm status rc=%s",
                      resultToString(rc).c_str());
        return false;
    }
    return status == NifmInternetConnectionStatus_Connected;
}

std::vector<std::uint8_t> getBytes(const std::string& url,
                                   const std::list<std::string>& headers,
                                   const ProgressCallback& onProgress,
                                   const AbortCheck& shouldAbort) {
    std::lock_guard<std::mutex> lk(g_themeHttpMutex);
    return performBytesLocked(url, headers, onProgress, shouldAbort);
}

void getMany(const std::vector<std::string>& urls,
             const std::function<void(std::size_t, std::vector<std::uint8_t>)>& onDone,
             const std::function<bool(std::size_t)>& cancelled) {
    std::lock_guard<std::mutex> lk(g_themeHttpMutex);
    performManyLocked(urls, onDone, cancelled);
}

std::string getText(const std::string& url,
                    const std::list<std::string>& headers,
                    const AbortCheck& shouldAbort) {
    auto bytes = getBytes(url, headers, {}, shouldAbort);
    return std::string(bytes.begin(), bytes.end());
}

std::uint64_t fetchUtcUnixTime(const AbortCheck& shouldAbort) {
    return performUtcUnixTime(shouldAbort);
}

} // namespace themeshop::http
