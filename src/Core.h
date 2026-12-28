// MIT License - Copyright (c) fintonlabs.com
// What the installer knows and does, with no interface: products, where files go, what is installed, copying, removing, samples.
#pragma once
#include "PublicKey.h"
#include "../third_party/monocypher/monocypher.h"
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <atomic>
#include <functional>
#include <memory>

namespace fl {

struct Product {
    juce::String id, name, version, blurb;
    juce::String file, sha256;  // its download
    juce::int64 size = 0;
    juce::StringArray files;    // the bundles inside, for example Tenet.vst3
    juce::StringArray replaces; // bundles from earlier names that must not stay next to this one
    bool samples = false;       // plays recordings that are downloaded separately
};

// ---- the update list ------------------------------------------------------
// updates.json names every plug-in, its version and its download, with a checksum for each. updates.json.sig2 signs it
// with Fintonlabs' own key, so a changed list or a swapped download is refused wherever it came from.
// (updates.json.sig is the same list signed with the first key, which only versions before 1.4 trust.)
struct Feed {
    static constexpr const char* standardBase = "https://github.com/justynroberts/audio-by-fintonlabs/releases/latest/download/";
   #if JUCE_MAC
    static constexpr const char* platform = "mac";
   #else
    static constexpr const char* platform = "windows";
   #endif

    juce::String base = standardBase; // a web address, or a folder when testing
    juce::int64 serial = 0;
    Product app;
    std::vector<Product> products;

    static bool signatureIsGood(const juce::MemoryBlock& text, const juce::String& hex) {
        juce::MemoryBlock sig; sig.loadFromHexString(hex.trim());
        return sig.getSize() == 64 && crypto_eddsa_check((const uint8_t*) sig.getData(), kUpdateKey, (const uint8_t*) text.getData(), text.getSize()) == 0;
    }

    std::unique_ptr<juce::InputStream> open(const juce::String& name) const {
        if (!base.startsWith("https://")) { auto in = std::make_unique<juce::FileInputStream>(juce::File(base).getChildFile(name)); return in->openedOk() ? std::move(in) : nullptr; }
        int status = 0;
        auto in = juce::URL(base + name).createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs(15000).withNumRedirectsToFollow(5).withStatusCode(&status));
        return status == 200 ? std::move(in) : nullptr;
    }

    juce::Result load(juce::int64 lowestSerial) {
        const auto a = open("updates.json"), b = open("updates.json.sig2");
        if (a == nullptr || b == nullptr) return juce::Result::fail("Could not reach the plug-in list. Check your internet connection and try again.");
        juce::MemoryBlock text; a->readIntoMemoryBlock(text, 1 << 20);
        if (!signatureIsGood(text, b->readEntireStreamAsString())) return juce::Result::fail("The plug-in list did not pass its security check, so nothing was changed.");
        const auto json = juce::JSON::parse(text.toString());
        serial = (juce::int64) json["serial"];
        if (serial < lowestSerial) return juce::Result::fail("The plug-in list is older than one already seen, so nothing was changed.");
        app = read(json["app"]); products.clear();
        if (const auto* list = json["products"].getArray()) for (const auto& v : *list) if (auto p = read(v); p.id.isNotEmpty() && p.file.isNotEmpty()) products.push_back(p);
        return products.empty() ? juce::Result::fail("There are no plug-ins for this system yet.") : juce::Result::ok();
    }

private:
    static bool plain(const juce::String& n) { return n.isNotEmpty() && n.length() < 120 && !n.startsWithChar('.') && !n.startsWithChar('-') && !n.containsAnyOf("/\\:\"'\n"); }
    static Product read(const juce::var& v) {
        Product p; const auto here = v[platform];
        p.id = v["id"].toString(); p.name = v["name"].toString(); p.version = v["version"].toString(); p.blurb = v["blurb"].toString(); p.samples = (bool) v["samples"];
        if (plain(here["file"].toString())) p.file = here["file"].toString();
        p.sha256 = here["sha256"].toString().toLowerCase(); p.size = (juce::int64) here["size"];
        if (const auto* a = here["bundles"].getArray()) for (const auto& f : *a) if (plain(f.toString())) p.files.add(f.toString());
        if (const auto* a = v["replaces"].getArray()) for (const auto& f : *a) if (plain(f.toString())) p.replaces.add(f.toString());
        if (p.files.isEmpty()) p.file.clear();
        return p;
    }
};

using Progress = std::function<bool(juce::int64 done, juce::int64 total)>; // return false to stop

struct TempFolder {
   #if JUCE_WINDOWS // this runs with administrator rights there, so it unpacks where only administrators can write
    static juce::File parent() { return juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Fintonlabs"); }
   #else
    static juce::File parent() { return juce::File::getSpecialLocation(juce::File::tempDirectory); }
   #endif
    juce::File dir = parent().getNonexistentChildFile("fintonlabs-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()), "");
    TempFolder() { dir.createDirectory(); }
    ~TempFolder() { dir.deleteRecursively(); }
};

// Downloads one product, checks it, and unpacks it into dir.
inline juce::Result fetch(const Feed& feed, const Product& p, const juce::File& dir, const Progress& report) {
    const auto in = feed.open(p.file);
    if (in == nullptr) return juce::Result::fail("Could not download " + p.name + ". Check your internet connection and try again.");
    const auto zipFile = dir.getChildFile(p.file);
    {
        juce::FileOutputStream out(zipFile); if (!out.openedOk()) return out.getStatus();
        juce::HeapBlock<char> buf(1 << 17); juce::int64 done = 0;
        for (int n; (n = in->read(buf, 1 << 17)) > 0;) {
            done += n; if (done > p.size) return juce::Result::fail(p.name + " did not pass its security check, so it was not installed.");
            if (!out.write(buf, (size_t) n)) return juce::Result::fail("The disk is full.");
            if (!report(done, p.size)) return juce::Result::fail("Stopped");
        }
    }
    if (juce::SHA256(zipFile).toHexString().toLowerCase() != p.sha256) return juce::Result::fail(p.name + " did not arrive intact, so it was not installed. Try again.");
   #if JUCE_MAC
    juce::ChildProcess ditto; // keeps signatures and permissions exactly
    if (!ditto.start(juce::StringArray{"/usr/bin/ditto", "-x", "-k", zipFile.getFullPathName(), dir.getFullPathName()})) return juce::Result::fail("Could not unpack " + p.name);
    ditto.readAllProcessOutput(); ditto.waitForProcessToFinish(120000);
    if (ditto.getExitCode() != 0) return juce::Result::fail("Could not unpack " + p.name);
    for (const auto& f : p.files) { // signed by Fintonlabs, and by nobody else
        juce::ChildProcess sign;
        sign.start(juce::StringArray{"/usr/bin/codesign", "--verify", "--strict", "--deep", "-R=anchor apple generic and certificate leaf[subject.OU] = \"2H574B6N62\"", dir.getChildFile(f).getFullPathName()});
        sign.readAllProcessOutput(); sign.waitForProcessToFinish(60000);
        if (sign.getExitCode() != 0) return juce::Result::fail(f + " did not pass its security check, so it was not installed.");
    }
   #else
    juce::ZipFile zip(zipFile);
    if (const auto r = zip.uncompressTo(dir); r.failed()) return r;
   #endif
    zipFile.deleteFile();
    for (const auto& f : p.files) if (!dir.getChildFile(f).exists()) return juce::Result::fail(f + " is missing from the download");
    return juce::Result::ok();
}

// ---- places ---------------------------------------------------------------
struct Places {
    juce::File root;    // set for a dry run into a test folder
    juce::File shared;  // the all-users folder on a Mac, where people drag plug-ins by hand
    static Places standard() { Places p;
       #if JUCE_MAC
        p.shared = juce::File("/Library/Audio/Plug-Ins");
       #endif
        return p; }
    static juce::String formatFolder(const juce::String& bundle) {
        if (bundle.endsWithIgnoreCase(".component")) return "Components";
        return bundle.endsWithIgnoreCase(".clap") ? "CLAP" : "VST3";
    }
    juce::File plugins() const {
        if (root != juce::File()) return root.getChildFile("Plug-Ins");
       #if JUCE_MAC
        return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Audio/Plug-Ins");
       #else
        return juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Common Files");
       #endif
    }
    juce::File target(const juce::String& bundle) const { return plugins().getChildFile(formatFolder(bundle)).getChildFile(bundle); }
    juce::File sharedCopy(const juce::String& bundle) const { return shared == juce::File() ? juce::File() : shared.getChildFile(formatFolder(bundle)).getChildFile(bundle); }
    juce::File data() const { // the folder Struay itself reads
        return root != juce::File() ? root.getChildFile("Struay") : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
           #if JUCE_MAC
            .getChildFile("Application Support")
           #endif
            .getChildFile("Struay");
    }
};

// ---- what is there now ----------------------------------------------------
inline juce::String versionOf(const juce::File& bundle) {
    if (!bundle.exists()) return {};
    if (const auto plist = bundle.getChildFile("Contents/Info.plist"); plist.existsAsFile())
        if (const auto xml = juce::parseXML(plist)) if (const auto* dict = xml->getChildByName("dict"))
            for (auto* e : dict->getChildIterator()) if (e->hasTagName("key") && e->getAllSubText() == "CFBundleShortVersionString") if (auto* v = e->getNextElement()) return v->getAllSubText().trim();
    // Windows bundles have no plist: this installer leaves a note of the version beside the module
    if (const auto note = bundle.getChildFile("Contents/Resources/fintonlabs-version.txt"); note.existsAsFile()) return note.loadFileAsString().trim();
    if (const auto info = bundle.getChildFile("Contents/Resources/moduleinfo.json"); info.existsAsFile()) {
        const auto v = info.loadFileAsString().fromFirstOccurrenceOf("\"Version\"", false, false).fromFirstOccurrenceOf("\"", false, false).upToFirstOccurrenceOf("\"", false, false);
        if (v.isNotEmpty()) return v;
    }
    return "unknown";
}

inline int compareVersions(const juce::String& a, const juce::String& b) {
    const auto x = juce::StringArray::fromTokens(a, ".", ""), y = juce::StringArray::fromTokens(b, ".", "");
    for (int i = 0; i < juce::jmax(x.size(), y.size()); ++i) if (const int d = x[i].getIntValue() - y[i].getIntValue()) return d;
    return 0;
}

struct Installed {
    juce::String version;       // empty when nothing is installed; the oldest one when the formats differ
    bool complete = false;      // every format is in place
    juce::Array<juce::File> shared, old; // copies in the all-users folder, and earlier names
    bool current(const Product& p) const { return complete && shared.isEmpty() && old.isEmpty() && version != "unknown" && compareVersions(version, p.version) >= 0; }
};

inline Installed look(const Product& p, const Places& at) {
    Installed s; s.complete = true;
    auto note = [&](const juce::String& v) { if (v.isNotEmpty() && (s.version.isEmpty() || v == "unknown" || compareVersions(v, s.version) < 0)) s.version = v; };
    for (const auto& f : p.files) {
        const auto v = versionOf(at.target(f)); if (v.isEmpty()) s.complete = false;
        if (v != "unknown" || at.target(f).isDirectory()) note(v); // a plain file, such as a CLAP on Windows, cannot say its version; the bundle installed with it does
        if (const auto c = at.sharedCopy(f); c != juce::File() && c.exists()) { s.shared.add(c); note(versionOf(c)); }
    }
    for (const auto& f : p.replaces) for (const auto& c : {at.target(f), at.sharedCopy(f)}) if (c != juce::File() && c.exists()) s.old.add(c);
    return s;
}

// A music program that is open now, or an empty string. Replacing a plug-in under a running host can crash it.
inline juce::String openHost() {
    static const std::pair<const char*, const char*> hosts[] = { // process, name to show
        {"Live", "Ableton Live"}, {"Ableton Live", "Ableton Live"}, {"Logic Pro", "Logic Pro"}, {"Logic Pro X", "Logic Pro"}, {"GarageBand", "GarageBand"}, {"MainStage", "MainStage"},
        {"Bitwig Studio", "Bitwig Studio"}, {"REAPER", "REAPER"}, {"reaper", "REAPER"}, {"Cubase", "Cubase"}, {"Nuendo", "Nuendo"}, {"Studio One", "Studio One"},
        {"FL Studio", "FL Studio"}, {"FL64", "FL Studio"}, {"Pro Tools", "Pro Tools"}, {"ProTools", "Pro Tools"}, {"Reason", "Reason"}, {"Renoise", "Renoise"}, {"Digital Performer", "Digital Performer"}};
    juce::ChildProcess ps;
   #if JUCE_WINDOWS
    if (!ps.start("tasklist /fo csv /nh")) return {};
   #else
    if (!ps.start(juce::StringArray{"/bin/ps", "-axo", "comm="})) return {};
   #endif
    for (const auto& line : juce::StringArray::fromLines(ps.readAllProcessOutput())) {
       #if JUCE_WINDOWS
        const auto name = line.fromFirstOccurrenceOf("\"", false, false).upToFirstOccurrenceOf("\"", false, false).upToLastOccurrenceOf(".exe", false, true);
       #else
        const auto name = line.trim().fromLastOccurrenceOf("/", false, false);
       #endif
        for (const auto& h : hosts) if (name == h.first || (name.startsWith(juce::String(h.first) + " ") && name.substring((int) std::strlen(h.first) + 1).containsOnly("0123456789. LiteIntroSuiteStandardProAIE"))) return h.second;
    }
    return {};
}

// ---- changes --------------------------------------------------------------
inline bool copyBundle(const juce::File& from, const juce::File& to) {
   #if JUCE_MAC
    juce::ChildProcess ditto;
    if (!ditto.start(juce::StringArray{"/usr/bin/ditto", from.getFullPathName(), to.getFullPathName()})) return false;
    ditto.readAllProcessOutput(); ditto.waitForProcessToFinish(120000);
    return ditto.getExitCode() == 0;
   #else
    return from.isDirectory() ? from.copyDirectoryTo(to) : from.copyFileTo(to);
   #endif
}

// Puts one bundle in place. The old copy is only taken away once the new one is complete on the same disk.
inline juce::Result place(const juce::File& unpacked, const juce::String& version, const juce::File& dest) {
    const auto bundle = dest.getFileName();
    const auto fresh = dest.getSiblingFile("." + bundle + ".new"), aside = dest.getSiblingFile("." + bundle + ".old");
    if (const auto r = dest.getParentDirectory().createDirectory(); r.failed()) return r;
    fresh.deleteRecursively(); aside.deleteRecursively();
    if (!copyBundle(unpacked, fresh)) { fresh.deleteRecursively(); return juce::Result::fail("Could not write to " + dest.getParentDirectory().getFullPathName()); }
   #if !JUCE_MAC
    if (fresh.isDirectory()) { const auto note = fresh.getChildFile("Contents/Resources/fintonlabs-version.txt"); note.create(); note.replaceWithText(version); }
   #else
    juce::ignoreUnused(version);
   #endif
    if (dest.exists() && !dest.moveFileTo(aside)) { fresh.deleteRecursively(); return juce::Result::fail(bundle + " is in use. Close your music software and try again."); }
    if (!fresh.moveFileTo(dest)) { if (aside.exists()) aside.moveFileTo(dest); fresh.deleteRecursively(); return juce::Result::fail("Could not put " + bundle + " in " + dest.getParentDirectory().getFullPathName()); }
    aside.deleteRecursively();
    return juce::Result::ok();
}

// Takes copies away: to the Trash where allowed; a Mac asks for a password for the ones in the all-users folder.
inline juce::Result takeAway(const juce::Array<juce::File>& files, bool mayAsk) {
    juce::StringArray locked;
    for (const auto& f : files) if (f.exists() && !(f.getParentDirectory().hasWriteAccess() && f.moveToTrash())) locked.add(f.getFullPathName());
    if (locked.isEmpty()) return juce::Result::ok();
    if (!mayAsk) return juce::Result::ok(); // a background update never asks for anything
   #if JUCE_MAC
    juce::StringArray cmd{"/usr/bin/osascript", "-e", "on run argv", "-e", "set c to \"/bin/rm -rf --\"", "-e", "repeat with f in argv", "-e", "set c to c & space & quoted form of f", "-e", "end repeat",
                          "-e", "do shell script c with prompt \"Audio by Fintonlabs needs to remove older copies of its plug-ins from the shared folder.\" with administrator privileges", "-e", "end run"};
    cmd.addArray(locked);
    juce::ChildProcess p;
    if (p.start(cmd)) { p.readAllProcessOutput(); p.waitForProcessToFinish(5000); }
   #endif
    for (const auto& f : locked) if (juce::File(f).exists()) return juce::Result::fail("An older copy is still in " + juce::File(f).getParentDirectory().getFullPathName() + ". Remove it by hand, or your music software may load that one.");
    return juce::Result::ok();
}

// Download, check and install one product, then clear older copies out of the way.
inline juce::Result install(const Feed& feed, const Product& p, const Places& at, bool mayAsk, const Progress& report) {
    const auto before = look(p, at);
    TempFolder temp;
    if (const auto r = fetch(feed, p, temp.dir, report); r.failed()) return r;
    for (const auto& f : p.files) if (const auto r = place(temp.dir.getChildFile(f), p.version, at.target(f)); r.failed()) return r;
    auto extra = before.shared; extra.addArray(before.old);
    return takeAway(extra, mayAsk);
}

// ---- Struay's piano -------------------------------------------------------
struct Samples {
    static constexpr const char* url = "https://codeload.github.com/sfzinstruments/SalamanderGrandPiano/zip/3382bf9496bba2486f5ab0de55a264d1dfc38404";
    static constexpr int count = 641;
    static juce::File folder(const Places& at) { return at.data().getChildFile("SalamanderGrandPiano"); }
    static bool complete(const juce::File& f) { return f.getChildFile("Samples/A0v1.flac").existsAsFile() && f.getChildFile("Samples").getNumberOfChildFiles(juce::File::findFiles, "*.flac") >= count; }
    static bool present(const Places& at) {
        if (complete(folder(at))) return true;
        const auto note = at.data().getChildFile("samples-folder.txt"); // a folder the player chose in Struay
        const auto path = note.loadFileAsString().trim();
        return juce::File::isAbsolutePath(path) && juce::File(path).getChildFile("A0v1.flac").existsAsFile();
    }
    // report(megabytes so far, unpacking) returns false to stop.
    static juce::Result fetch(const Places& at, const std::function<bool(int, bool)>& report) {
        const auto dest = folder(at), zipFile = at.data().getChildFile("samples-download.zip"), temp = at.data().getChildFile("samples-unpacking");
        if (const auto r = at.data().createDirectory(); r.failed()) return r;
        if (at.data().getBytesFreeOnVolume() < (juce::int64) 1700 * 1000 * 1000) return juce::Result::fail("The piano samples need 1.7 GB of free space while they unpack.");
        struct Tidy { juce::File a, b; ~Tidy() { a.deleteFile(); b.deleteRecursively(); } } tidy{zipFile, temp};
        zipFile.deleteFile(); temp.deleteRecursively();
        {
            int status = 0;
            const auto in = juce::URL(url).createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs(20000).withNumRedirectsToFollow(5).withStatusCode(&status));
            if (in == nullptr || status != 200) return juce::Result::fail("Could not reach the piano samples. Check your internet connection and try again.");
            juce::FileOutputStream out(zipFile); if (!out.openedOk()) return out.getStatus();
            juce::HeapBlock<char> buf(1 << 18); juce::int64 done = 0;
            for (;;) {
                const int n = in->read(buf, 1 << 18);
                if (n <= 0) break;
                if (!out.write(buf, (size_t) n)) return juce::Result::fail("The disk is full.");
                done += n; if (!report((int) (done / 1000000), false)) return juce::Result::fail("Stopped");
            }
        }
        juce::ZipFile zip(zipFile); const int n = zip.getNumEntries();
        if (n < count) return juce::Result::fail("The download was cut short. Try again.");
        for (int i = 0; i < n; ++i) {
            if (const auto r = zip.uncompressEntry(i, temp); r.failed()) return r;
            if (!report(100 * (i + 1) / n, true)) return juce::Result::fail("Stopped");
        }
        const auto inner = temp.findChildFiles(juce::File::findDirectories, false);
        if (inner.size() != 1 || !complete(inner[0])) return juce::Result::fail("The piano samples did not unpack completely. Try again.");
        if (dest.exists()) dest.deleteRecursively();
        if (!inner[0].moveFileTo(dest)) return juce::Result::fail("Could not put the samples in " + dest.getFullPathName());
        return at.data().getChildFile("samples-folder.txt").replaceWithText(dest.getChildFile("Samples").getFullPathName()) ? juce::Result::ok() : juce::Result::fail("Could not save the samples location");
    }
};

} // namespace fl
