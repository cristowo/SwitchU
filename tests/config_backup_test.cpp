// The copy brings back what was there, and nothing that was not.
#include "core/ConfigBackup.hpp"
#undef NDEBUG
#include <cassert>
#include <iterator>
#include <unistd.h>

namespace fs = std::filesystem;
namespace bk = switchu::backup;

static void write(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << s;
}
static std::string read(const fs::path& p) {
    std::ifstream f(p);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main() {
    const fs::path r = fs::temp_directory_path() / ("switchu_backup_" + std::to_string(getpid()));
    write(r / "settings.json", "a");
    write(r / "layout.json", "orden");
    write(r / "widgets/widgets.json", "w");
    write(r / "widgets/assets/foto.png", "png");
    write(r / "lock_password", "1234");

    assert(bk::date(r).empty());
    assert(!bk::restoreIfAsked(r));            // nobody asked
    assert(bk::askRestore(r));
    assert(!bk::restoreIfAsked(r));            // asked, but there is no copy
    assert(read(r / "layout.json") == "orden"); // and nothing was touched
    assert(!fs::exists(r / "restore_backup"));

    assert(bk::save("25/12/2026", r));
    assert(bk::date(r) == "25/12/2026");
    assert(!fs::exists(r / "backup/lock_password"));
    assert(!fs::exists(r / "backup.part"));

    write(r / "layout.json", "otro");
    write(r / "layout.json.bak", "viejo");
    write(r / "folders.json", "nueva");
    write(r / "folders.bak", "nueva");
    write(r / "widgets/assets/luego.png", "x");
    fs::remove(r / "widgets/assets/foto.png");
    assert(bk::askRestore(r));
    assert(bk::restoreIfAsked(r));
    assert(read(r / "layout.json") == "orden");
    assert(!fs::exists(r / "layout.json.bak"));
    assert(!fs::exists(r / "folders.json") && !fs::exists(r / "folders.bak"));
    assert(read(r / "widgets/assets/foto.png") == "png");
    assert(!fs::exists(r / "widgets/assets/luego.png"));
    assert(read(r / "lock_password") == "1234");
    assert(read(r / "before_restore/layout.json") == "otro");
    assert(read(r / "before_restore/widgets/assets/luego.png") == "x");
    assert(!bk::restoreIfAsked(r));            // once only
    assert(bk::date(r) == "25/12/2026");       // the copy stays

    write(r / "settings.json", "b");
    assert(bk::save("26/12/2026", r));         // over the old one
    assert(read(r / "backup/settings.json") == "b");
    fs::remove_all(r);
}
