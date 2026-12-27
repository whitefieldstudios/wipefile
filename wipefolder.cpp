// MIT License
// 
// Copyright (c) 2026 White Field Studios
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// -----------------------------------------------------------------------------
//
// wipefolder.cpp
//
//   Command line utility that wipes everything inside a folder, including all
//   subfolders. Each file is overwritten with zero bytes, renamed to a random
//   string to obscure metadata, and deleted. The emptied folders are then
//   renamed and deleted the same way. Companion to wipefile.cpp.
//
//   WARNING / DISCLAIMER:
//     Use this tool at your own risk. This program permanently destroys data. 
//     The author (White Field Studios) is not responsible or liable for any 
//     accidental data loss, file corruption, or system damage resulting from 
//     the use or misuse of this software.
//
//   Requires C++17 or newer for std::filesystem.
//
//   Build:
//     c++ -std=c++17 -O2 -o wipefolder wipefolder.cpp
//
//   Usage:
//     wipefolder <folder1> [folder2 ...]
//     wipefolder -k <folder1> [folder2 ...]
//     wipefolder -w <options> <folder1> [folder2 ...]
//     wipefolder -n <folder1> [folder2 ...]
//     wipefolder --help | -h | /?
//
#include <iostream>
#include <sstream>
#include <fstream>
#include <vector>
#include <string>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <system_error>
#include <filesystem>
#include <random>

using namespace std;
namespace fs = std::filesystem;

#ifdef _WIN32
using ArgChar = wchar_t;
#else
using ArgChar = char;
#endif

// Structure to hold multiple middle wipe commands
struct MidWipe {
    long long startPos; // 0-based offset, or -2 to center the wipe in the file
    long long len;
};

// What to do to each file
struct WipeOptions {
    long long begByteLen = -1; // -1 means full file wipe
    long long endByteLen = 0;
    vector<MidWipe> midWipes;
    bool removeFiles = true;
    bool dryRun = false; // Report actions without modifying anything
};

// Running totals, used for the confirmation prompt and the final summary
struct Totals {
    unsigned long long files = 0;
    unsigned long long folders = 0;
    unsigned long long others = 0; // symbolic links and special files
    unsigned long long bytes = 0;
    unsigned long long errors = 0;
};

// Print full usage information to stdout.
static void showHelp() {
    cout <<
        "wipefolder -- securely zero-fill, scramble the names of, and delete everything in a folder\n"
        "\n"
        "Usage:\n"
        "  wipefolder <folder1> [folder2 ...]\n"
        "  wipefolder -k <folder1> [folder2 ...]\n"
        "  wipefolder -w <options> <folder1> [folder2 ...]\n"
        "  wipefolder -n <folder1> [folder2 ...]\n"
        "  wipefolder --help | -h | /?\n"
        "\n"
        "Every parameter must be a folder. To wipe a single file, use wipefile.\n"
        "\n"
        "Without flags, every file in the folder and all of its subfolders is zeroed,\n"
        "renamed to a random string, and deleted. The folders are then renamed and\n"
        "deleted too. You are asked to confirm before anything is changed.\n"
        "\n"
        "Global Flags:\n"
        "  -k   Keep the files and folders. Overrides all other deletion logic; nothing is\n"
        "       renamed or deleted after the wipe completes.\n"
        "  -n, --dry-run\n"
        "       Show what would be done without modifying anything. Each file is still\n"
        "       opened for read/write to confirm it is accessible, but no bytes are\n"
        "       written and nothing is renamed or deleted.\n"
        "  -y, --yes\n"
        "       Do not ask for confirmation (for use in scripts).\n"
        "\n"
        "The -w options are applied to each file individually.\n"
        "\n"
        "Standard Options List <beg,end,del> (no spaces allowed, comma separated):\n"
        "  beg  Number of zero bytes to write at the beginning. Use -1 for entire file.\n"
        "  end  Number of zero bytes to write at the end. Ignored if beg is -1.\n"
        "  del  1 = delete the files and folders after wiping, 0 = keep them.\n"
        "\n"
        "Alternative Letter Syntax (case-insensitive, separated by commas):\n"
        "  B#     Zero '#' bytes at the beginning. Defaults to 1024 if omitted.\n"
        "  E#     Zero '#' bytes at the end. Defaults to 1024 if omitted.\n"
        "  M#,#   Zero in the middle. First '#' is the 1-based start position,\n"
        "         second '#' is the number of zero bytes to write. Second defaults to 1024.\n"
        "         If M is provided with no numbers at all, it centers a 1024 byte wipe in the file.\n"
        "         You can provide multiple M parameters (e.g. M10,20,M100,50).\n"
        "  K      Keep the files and folders. If K is omitted, they are deleted.\n"
        "\n"
        "Safety:\n"
        "  Symbolic links are never followed. The link is deleted, not what it points to.\n"
        "  These folders are refused: the root folder, your home folder, the current\n"
        "  folder, and any folder that contains your home folder or the current folder.\n"
        "  If a file cannot be wiped, it is not deleted, and neither are its parent folders.\n"
        "\n"
        "Examples:\n"
        "  wipefolder -n OldStuff\n"
        "      List what would happen to everything in OldStuff without touching it.\n"
        "  wipefolder OldStuff\n"
        "      Zero every file in OldStuff, randomize the names, and delete it all.\n"
        "  wipefolder -k OldStuff\n"
        "      Zero every file in OldStuff but keep the files and folders.\n"
        "  wipefolder -w B,E Folder1 Folder2\n"
        "      Zero first 1024 and last 1024 bytes of every file, then delete it all.\n"
        "\n"
        "Exit code is 0 on success, 1 on any error or if you do not confirm.\n";
}

// Split a string on a delimiter, discarding empty tokens.
static vector<string> splitString(const string& str, char delimiter) {
    vector<string> tokens;
    istringstream iss(str);
    string token;

    while (getline(iss, token, delimiter)) {
        if (!token.empty()) {
            tokens.push_back(token);
        }
    }
    return tokens;
}

static bool isDigitAt(const string& s, size_t idx) {
    return idx < s.length() && isdigit(static_cast<unsigned char>(s[idx]));
}

// Helper to extract an integer while parsing letter syntax, with a fallback default.
static long long readIntOrDefault(const string& s, size_t& idx, long long defaultVal) {
    size_t start = idx;
    while (isDigitAt(s, idx)) {
        idx++;
    }
    return idx > start ? stoll(s.substr(start, idx - start)) : defaultVal; // stoll throws if out of range
}

// Generate a random alphanumeric string for renaming
static string generateRandomFilename(size_t length) {
    const char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    static random_device rd;
    static mt19937 gen(rd());
    uniform_int_distribution<> dis(0, sizeof(chars) - 2);

    string result;
    for (size_t i = 0; i < length; ++i) {
        result += chars[dis(gen)];
    }
    return result;
}

static bool reportError(const string& action, const fs::path& path, const string& reason, Totals& totals) {
    cerr << "Error: Unable to " << action << " " << path.u8string();
    if (!reason.empty()) {
        cerr << ": " << reason;
    }
    cerr << endl;
    totals.errors++;
    return false;
}

// List the direct contents of a folder. The list is read completely before
// anything is changed, because renaming while iterating is unreliable.
static vector<fs::path> listFolder(const fs::path& folder, error_code& ec) {
    vector<fs::path> entries;
    fs::directory_iterator it(folder, ec), end;
    while (!ec && it != end) {
        entries.push_back(it->path());
        it.increment(ec);
    }

    // On non-Mac drives (e.g. exFAT), macOS keeps extra data for "name" in "._name"
    // and deletes it along with "name". Go through those first so they get zeroed.
    auto isCompanion = [](const fs::path& p) { return p.filename().native().rfind(fs::path("._").native(), 0) == 0; };
    sort(entries.begin(), entries.end(), [&](const fs::path& a, const fs::path& b) {
        bool ca = isCompanion(a), cb = isCompanion(b);
        return ca != cb ? ca : a < b;
    });
    return entries;
}

// Count what is in a folder, for the confirmation prompt.
static void countFolder(const fs::path& folder, Totals& totals) {
    error_code ec;
    totals.folders++;
    for (const auto& entry : listFolder(folder, ec)) {
        fs::file_status status = fs::symlink_status(entry, ec);
        if (fs::is_directory(status)) {
            countFolder(entry, totals);
        } else if (fs::is_regular_file(status)) {
            totals.files++;
            auto size = fs::file_size(entry, ec);
            if (!ec) {
                totals.bytes += size;
            }
        } else {
            totals.others++;
        }
    }
}

// Write zero bytes to part of a file, limited to the file's existing size.
static void zeroRange(fstream& file, long long pos, long long len, long long fileSize) {
    static const vector<char> zeros(65536, 0);

    if (pos < 0 || pos >= fileSize || len <= 0) {
        return;
    }
    long long remaining = std::min(len, fileSize - pos);
    file.seekp(pos, ios::beg);
    while (remaining > 0 && file) {
        long long chunkSize = std::min(remaining, static_cast<long long>(zeros.size()));
        file.write(zeros.data(), static_cast<streamsize>(chunkSize));
        remaining -= chunkSize;
    }
}

// Rename a file, link, or empty folder to a random name, then delete it.
static bool scrambleAndRemove(const fs::path& path, Totals& totals) {
    error_code ec;
    fs::path newPath = path.parent_path() / (generateRandomFilename(16) + ".tmp");

    fs::rename(path, newPath, ec);
    if (ec) {
        return reportError("rename", path, ec.message(), totals);
    }
    if (!fs::remove(newPath, ec)) {
        return reportError("delete", path, ec.message() + " (it is now named " + newPath.filename().u8string() + ")", totals);
    }
    return true;
}

// Overwrite one file with zero bytes, and optionally rename and delete it.
static bool wipeOneFile(const fs::path& path, const WipeOptions& opt, Totals& totals) {
    // Open for in-place binary read/write (does not truncate the file)
    fstream file(path, ios::in | ios::out | ios::binary);
    if (!file) {
        return reportError("open", path, "", totals);
    }

    file.seekg(0, ios::end);
    const long long fileSize = static_cast<long long>(file.tellg());
    if (fileSize < 0) {
        return reportError("read the size of", path, "", totals);
    }

    cout << (opt.dryRun ? "[dry run] " : "")
         << (opt.begByteLen == -1 ? "Zeroing " : "Partly zeroing ")
         << (opt.removeFiles ? "and deleting: " : "and keeping: ")
         << path.u8string() << " (" << fileSize << " bytes)" << endl;

    if (!opt.dryRun) {
        if (opt.begByteLen == -1) {
            zeroRange(file, 0, fileSize, fileSize);
        } else {
            zeroRange(file, 0, opt.begByteLen, fileSize);
            for (const auto& mw : opt.midWipes) {
                long long pos = mw.startPos;
                if (pos == -2) {
                    pos = std::max(0LL, fileSize / 2 - mw.len / 2); // auto-center
                }
                zeroRange(file, pos, mw.len, fileSize);
            }
            zeroRange(file, std::max(0LL, fileSize - opt.endByteLen), opt.endByteLen, fileSize);
        }

        // Closing flushes the zeroes. Never delete a file whose zeroes were not written.
        file.close();
        if (!file) {
            return reportError("write zeroes to", path, "file was not deleted", totals);
        }
        if (opt.removeFiles && !scrambleAndRemove(path, totals)) {
            return false;
        }
    }

    totals.files++;
    totals.bytes += static_cast<unsigned long long>(fileSize);
    return true;
}

// Wipe everything in a folder, deepest items first, then the folder itself.
// Returns true only if everything inside was handled without errors.
static bool wipeFolder(const fs::path& folder, const WipeOptions& opt, Totals& totals) {
    const string tag = opt.dryRun ? "[dry run] " : "";
    error_code ec;
    bool ok = true;

    vector<fs::path> entries = listFolder(folder, ec);
    if (ec) {
        ok = reportError("list", folder, ec.message(), totals);
    }

    for (const auto& entry : entries) {
        // symlink_status looks at a link itself instead of following it
        fs::file_status status = fs::symlink_status(entry, ec);

        if (status.type() == fs::file_type::not_found) {
            continue; // already gone, e.g. a "._name" companion removed by macOS
        }
        if (status.type() == fs::file_type::none) {
            ok = reportError("examine", entry, ec.message(), totals);
        } else if (fs::is_directory(status)) {
            ok = wipeFolder(entry, opt, totals) && ok;
        } else if (fs::is_regular_file(status)) {
            ok = wipeOneFile(entry, opt, totals) && ok;
        } else {
            // Symbolic link or special file (pipe, socket): there are no contents to zero
            cout << tag << (opt.removeFiles ? "Deleting link or special file: " : "Skipping link or special file: ")
                 << entry.u8string() << endl;
            if (opt.removeFiles && !opt.dryRun && !scrambleAndRemove(entry, totals)) {
                ok = false;
            } else {
                totals.others++;
            }
        }
    }

    if (opt.removeFiles) {
        if (!ok) {
            cerr << tag << "Keeping folder because of errors: " << folder.u8string() << endl;
            return false;
        }
        cout << tag << "Deleting folder: " << folder.u8string() << endl;
        if (!opt.dryRun && !scrambleAndRemove(folder, totals)) {
            return false;
        }
    }
    totals.folders++;
    return ok;
}

// True if 'inner' is the same folder as 'outer' or is somewhere inside it.
static bool isSameOrInside(fs::path inner, const fs::path& outer) {
    error_code ec;
    inner = fs::canonical(inner, ec);
    if (ec) {
        return false;
    }
    while (true) {
        if (fs::equivalent(inner, outer, ec)) {
            return true;
        }
        if (inner == inner.parent_path()) {
            return false;
        }
        inner = inner.parent_path();
    }
}

// Check a folder parameter. On success, 'resolved' is its full path.
static bool checkFolder(const fs::path& input, fs::path& resolved) {
    const string name = input.u8string();
    // Drop trailing slashes, which would make a link look like the folder it points to
    fs::path path(input);
    while (!path.has_filename() && path.has_relative_path()) {
        path = path.parent_path();
    }

    error_code ec;
    fs::file_status status = fs::symlink_status(path, ec);
    if (status.type() == fs::file_type::not_found) {
        cerr << "Error: Folder not found: " << name << endl;
        return false;
    }
    if (fs::is_symlink(status)) {
        cerr << "Error: " << name << " is a symbolic link. Specify the real folder instead." << endl;
        return false;
    }
    if (!fs::is_directory(status)) {
        cerr << "Error: " << name << " is not a folder. Use wipefile to wipe a file." << endl;
        return false;
    }

    resolved = fs::canonical(path, ec);
    if (ec) {
        cerr << "Error: Unable to resolve " << name << ": " << ec.message() << endl;
        return false;
    }

    if (resolved == resolved.root_path()) {
        cerr << "Error: Refusing to wipe the root folder: " << resolved.u8string() << endl;
        return false;
    }
    fs::path current = fs::current_path(ec);
    if (ec || isSameOrInside(current, resolved)) {
        cerr << "Error: Refusing to wipe the current folder or a folder that contains it: " << resolved.u8string() << endl;
        return false;
    }
#ifdef _WIN32
    for (const wchar_t* var : {L"HOME", L"USERPROFILE"}) {
        const wchar_t* home = _wgetenv(var);
#else
    for (const char* var : {"HOME", "USERPROFILE"}) {
        const char* home = getenv(var);
#endif
        if (home && *home && isSameOrInside(home, resolved)) {
            cerr << "Error: Refusing to wipe your home folder or a folder that contains it: " << resolved.u8string() << endl;
            return false;
        }
    }
    return true;
}

// Parse the -w options string. Throws an exception if it is not valid.
static void parseWipeOptions(string text, WipeOptions& opt) {
    // Strip surrounding quotes if the shell passed them literally (e.g. PowerShell)
    if (text.length() >= 2 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front()) {
        text = text.substr(1, text.length() - 2);
    }
    if (text.empty()) {
        throw runtime_error("the options string is empty");
    }

    bool useLetterSyntax = any_of(text.begin(), text.end(), [](unsigned char c) { return isalpha(c) != 0; });

    if (useLetterSyntax) {
        opt.begByteLen = 0;     // Turn off full wipe default
        opt.removeFiles = true; // Delete unless 'K' is found
        size_t i = 0;
        while (i < text.length()) {
            char c = static_cast<char>(toupper(static_cast<unsigned char>(text[i++])));
            if (c == 'K') {
                opt.removeFiles = false;
            }
            else if (c == 'B') {
                opt.begByteLen = readIntOrDefault(text, i, 1024);
            }
            else if (c == 'E') {
                opt.endByteLen = readIntOrDefault(text, i, 1024);
            }
            else if (c == 'M') {
                MidWipe mw{-2, 1024}; // no numbers: center 1024 bytes
                if (isDigitAt(text, i)) {
                    mw.startPos = readIntOrDefault(text, i, 1) - 1; // convert 1-based start to 0-based offset
                    if (mw.startPos < 0) {
                        throw runtime_error("M start position must be 1 or greater");
                    }
                    if (i < text.length() && text[i] == ',') {
                        i++; // skip separator
                    }
                    mw.len = readIntOrDefault(text, i, 1024);
                }
                opt.midWipes.push_back(mw);
            }
            else if (c != ',') { // Ignore stray commas
                throw runtime_error(string("invalid character '") + c + "'");
            }
        }
    }
    else {
        // Standard syntax (e.g. -w 1024,512,1)
        vector<string> parts = splitString(text, ',');
        if (parts.size() != 3) {
            throw runtime_error("standard options must be exactly 3 values, e.g. -w 1024,512,1");
        }
        long long values[3];
        for (int i = 0; i < 3; ++i) {
            size_t used = 0;
            values[i] = stoll(parts[i], &used);
            if (used != parts[i].length()) {
                throw runtime_error("standard options must be integers");
            }
        }
        if (values[0] < -1 || values[1] < 0 || (values[2] != 0 && values[2] != 1)) {
            throw runtime_error("beg must be -1 or greater, end must be 0 or greater, and del must be 0 or 1");
        }
        opt.begByteLen = values[0];
        opt.endByteLen = values[1];
        opt.removeFiles = values[2] == 1;
    }
}

static int run(int argc, ArgChar* argv[]) {
    WipeOptions opt;
    vector<fs::path> names;
    bool forceKeep = false; // Overrides removeFiles if -k is passed
    bool skipConfirm = false;

    if (argc < 2) {
        showHelp();
        return 1;
    }

    // Parse command line arguments
    for (int i = 1; i < argc; ++i) {
        string arg = fs::path(argv[i]).u8string();

        if (arg == "--help" || arg == "-h" || arg == "/?") {
            showHelp();
            return 0;
        }
        else if (arg == "-k") {
            forceKeep = true;
        }
        else if (arg == "-n" || arg == "--dry-run") {
            opt.dryRun = true;
        }
        else if (arg == "-y" || arg == "--yes") {
            skipConfirm = true;
        }
        else if (arg == "-w") {
            if (i + 1 >= argc) {
                cerr << "Error: -w flag requires an options string (e.g., -w B1024,K)" << endl;
                return 1;
            }
            try {
                parseWipeOptions(fs::path(argv[++i]).u8string(), opt);
            } catch (const exception& e) {
                cerr << "Error in -w options: " << e.what() << endl;
                return 1;
            }
        }
        else if (!arg.empty() && arg[0] == '-') {
            cerr << "Error: Unknown option " << arg << " (for a folder with that name, use ./" << arg << ")" << endl;
            return 1;
        }
        else {
            names.emplace_back(argv[i]);
        }
    }

    if (names.empty()) {
        cerr << "Error: No folders specified for wiping. Use --help for usage." << endl;
        return 1;
    }
    if (forceKeep) {
        opt.removeFiles = false;
    }

    // Check every parameter before changing anything
    vector<fs::path> folders;
    for (const auto& name : names) {
        fs::path resolved;
        if (!checkFolder(name, resolved)) {
            cerr << "Nothing was changed." << endl;
            return 1;
        }
        folders.push_back(resolved);
    }

    if (!opt.dryRun && !skipConfirm) {
        cout << "About to permanently wipe " << (opt.removeFiles ? "and delete" : "(but not delete)") << ":" << endl;
        for (const auto& folder : folders) {
            Totals found;
            countFolder(folder, found);
            cout << "  " << folder.u8string() << "\n    " << found.files << " files, "
                 << found.folders - 1 << " subfolders, " << found.bytes << " bytes" << endl;
        }
        cout << "This cannot be undone. Type yes to continue: " << flush;
        string answer;
        getline(cin, answer);
        if (!answer.empty() && answer.back() == '\r') {
            answer.pop_back();
        }
        if (answer != "yes") {
            cout << "Cancelled. Nothing was changed." << endl;
            return 1;
        }
    }

    Totals totals;
    for (const auto& folder : folders) {
        wipeFolder(folder, opt, totals);
    }

    cout << "\n" << (opt.dryRun ? "[dry run] Would have " : "")
         << (opt.removeFiles ? (opt.dryRun ? "wiped and deleted " : "Wiped and deleted ")
                             : (opt.dryRun ? "wiped and kept " : "Wiped and kept "))
         << totals.files << " files (" << totals.bytes << " bytes), "
         << totals.folders << " folders, " << totals.others << " links or special files. Errors: "
         << totals.errors << endl;
    if (opt.dryRun) {
        cout << "[dry run] No changes made." << endl;
    }
    return totals.errors == 0 ? 0 : 1;
}

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
#else
int main(int argc, char* argv[]) {
#endif
    try {
        return run(argc, argv);
    } catch (const exception& e) {
        cerr << "Error: " << e.what() << endl;
        return 1;
    }
}
