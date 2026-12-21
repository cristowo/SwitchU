#include "media_transfer.hpp"
#include "transport.hpp"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <memory>
#include <strings.h>
#include <vector>

namespace switube::native {
namespace {

// One response: checked once its headers are in, then its body goes straight
// to the sink as it arrives.
struct Response {
    CURL* handle = nullptr;
    const std::function<bool(std::span<const std::uint8_t>)>* consume = nullptr;
    std::size_t offset = 0, total = 0; // total 0: not known yet
    std::size_t first = 0, last = 0, rangeTotal = 0;
    bool hasRange = false, checked = false;
    std::string error;
    std::vector<std::uint8_t> head; // the first bytes, for the container check
};

bool isAudioContainer(std::span<const std::uint8_t> bytes) {
    constexpr std::uint8_t webm[] = {0x1a, 0x45, 0xdf, 0xa3};
    return (bytes.size() >= sizeof(webm) && std::memcmp(bytes.data(), webm, sizeof(webm)) == 0)
        || (bytes.size() >= 8 && std::memcmp(bytes.data() + 4, "ftyp", 4) == 0);
}

// The status and Content-Range of the response about to be written.
bool check(Response& r) {
    long status = 0;
    curl_easy_getinfo(r.handle, CURLINFO_RESPONSE_CODE, &status);
    if (status == 206 && r.hasRange && r.first == r.offset && (!r.total || r.rangeTotal == r.total)) {
        r.total = r.rangeTotal;
        return true;
    }
    curl_off_t length = -1;
    curl_easy_getinfo(r.handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length);
    if (status == 200 && !r.offset && length > 0 && static_cast<std::uint64_t>(length) <= maxAudioBytes &&
        (!r.total || static_cast<std::size_t>(length) == r.total)) {
        r.total = static_cast<std::size_t>(length);
        return true;
    }
    r.error = "The audio server returned an incomplete byte range.";
    return false;
}

} // namespace

std::string transferAudio(const std::string& url, std::uint64_t expectedBytes,
    const std::atomic<bool>& cancelled,
    const std::function<bool(std::span<const std::uint8_t>)>& consume) {
    if (url.rfind("https://", 0) != 0 || expectedBytes > maxAudioBytes)
        return "Audio URL or size is unsupported.";
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    if (!curl) return "Could not initialize the audio connection.";

    auto* handle = curl.get();
    configure(handle, &cancelled);
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(handle, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 8L);
    // No overall timeout: the whole song comes in one response. A stall ends it.
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_TIME, 10L);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(handle, CURLOPT_USERAGENT,
        "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15");

    Response response;
    response.handle = handle;
    response.consume = &consume;
    response.total = static_cast<std::size_t>(expectedBytes);
    curl_easy_setopt(handle, CURLOPT_HEADERDATA, &response);
    curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, +[](char* data, size_t size, size_t count, void* context) -> size_t {
        auto& r = *static_cast<Response*>(context);
        const auto length = size * count;
        // A redirect has its own headers: keep only the final response's.
        if (length >= 5 && std::memcmp(data, "HTTP/", 5) == 0) {
            r.hasRange = false;
        } else if (length > 14 && length < 128 && strncasecmp(data, "Content-Range:", 14) == 0) {
            char header[128]{};
            std::memcpy(header, data + 14, length - 14);
            unsigned long long first = 0;
            unsigned long long last = 0;
            unsigned long long total = 0;
            if (std::sscanf(header, " bytes %llu-%llu/%llu", &first, &last, &total) == 3 &&
                first <= last && last < total && total <= maxAudioBytes) {
                r.first = first;
                r.last = last;
                r.rangeTotal = total;
                r.hasRange = true;
            }
        }
        return length;
    });
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, +[](char* data, size_t size, size_t count, void* context) -> size_t {
        auto& r = *static_cast<Response*>(context);
        const auto length = size * count;
        if (!r.checked) {
            long status = 0;
            curl_easy_getinfo(r.handle, CURLINFO_RESPONSE_CODE, &status);
            if (status >= 300 && status < 400) return length; // a redirect's own body
            if (!check(r)) return 0;
            r.checked = true;
        }
        if (length > r.total - r.offset) {
            r.error = "The audio server sent more than the song.";
            return 0;
        }
        std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(data), length);
        if (!r.offset || r.head.size() < 8) {
            r.head.insert(r.head.end(), bytes.begin(), bytes.begin() + std::min<std::size_t>(length, 8 - r.head.size()));
            if (r.head.size() >= 8 && !isAudioContainer(r.head)) {
                r.error = "The audio server did not return a WebM or M4A stream.";
                return 0;
            }
        }
        if (!(*r.consume)(bytes)) {
            r.error = "Could not save or buffer the audio.";
            return 0;
        }
        r.offset += length;
        return length;
    });

    // ponytail: the whole song in one request. YouTube answers a URL's first
    // request, but cuts (HTTP 403) later ranges of label songs without a PO
    // token, at whatever pace they're asked. A dropped connection resumes
    // from where it got to, at most three times without progress.
    for (int tries = 0; tries < 3 && !cancelled;) {
        const auto request = std::to_string(response.offset) + "-";
        curl_easy_setopt(handle, CURLOPT_RANGE, request.c_str());
        const auto before = response.offset;
        response.checked = false;
        response.hasRange = false;
        response.error.clear();
        const auto rc = switchu::tls::perform(handle, url, switchu::tls::kHomeCerts);
        if (cancelled) return "Audio request cancelled.";
        if (!response.error.empty()) return response.error;
        if (response.total && response.offset == response.total) return {};
        long status = 0;
        curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
        if (status >= 400) return "Audio server returned HTTP " + std::to_string(status) + ".";
        if (rc == CURLE_OK && !response.checked) return "The audio server returned no audio.";
        tries = response.offset > before ? 0 : tries + 1;
        if (tries >= 3)
            return rc != CURLE_OK ? std::string("Audio connection failed: ") + curl_easy_strerror(rc) + "."
                                  : "The audio stream ended early.";
    }
    return "Audio request cancelled.";
}

} // namespace switube::native
