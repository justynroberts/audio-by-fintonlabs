// MIT License - Copyright (c) fintonlabs.com
// The part that keeps things current: what the app remembers, its own place on disk, the background check, and one unattended update run.
#pragma once
#include "Core.h"
#if JUCE_MAC
 #include <unistd.h>
#endif

namespace fl {

struct Settings {
    juce::File file;
    juce::var data;
    explicit Settings(const Places& at)
        : file((at.root != juce::File() ? at.root : at.data().getParentDirectory()).getChildFile("Fintonlabs").getChildFile("installer.json")), data(juce::JSON::parse(file)) {
        if (!data.isObject()) data = new juce::DynamicObject();
    }
    juce::int64 serial() const { return (juce::int64) data["serial"]; }
    bool autoUpdate() const { return !data.hasProperty("autoUpdate") || (bool) data["autoUpdate"]; }
    void set(const juce::Identifier& key, const juce::var& v) { data.getDynamicObject()->setProperty(key, v); file.create(); file.replaceWithText(juce::JSON::toString(data)); }
    void log(const juce::String& line) const {
        const auto f = file.getSiblingFile("updates.log");
        if (f.getSize() > 200000) f.deleteFile();
        f.create(); f.appendText(juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M  ") + line + "\n");
    }
};

inline bool run(const juce::StringArray& cmd) { juce::ChildProcess p; if (!p.start(cmd)) return false; p.readAllProcessOutput(); p.waitForProcessToFinish(60000); return p.getExitCode() == 0; }

// ---- the app's own copy, which the background check runs ----
struct Background {
    Places at; juce::String feed; bool ignoreHosts = false; // the last two only matter in a test folder
    bool test() const { return at.root != juce::File(); }
    juce::String label() const { return juce::String("com.fintonlabs.audio-updater") + (test() ? "-test" : ""); }

    static juce::File self() { return juce::File::getSpecialLocation(juce::File::currentApplicationFile); }
    juce::File home() const {
       #if JUCE_MAC
        if (test()) return at.root.getChildFile("Applications/Audio by Fintonlabs.app");
        const juce::File shared("/Applications");
        const auto apps = shared.hasWriteAccess() ? shared : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Applications");
        return apps.getChildFile("Audio by Fintonlabs.app");
       #else
        if (test()) return at.root.getChildFile("Audio by Fintonlabs.exe");
        return juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Fintonlabs").getChildFile("Audio by Fintonlabs.exe");
       #endif
    }
    bool isHome() const { const auto a = self(), b = home(); return a == b || (b.exists() && a.getFileIdentifier() == b.getFileIdentifier()); } // the same place can be spelled two ways
    static juce::File program(const juce::File& app) {
       #if JUCE_MAC
        return app.getChildFile("Contents/MacOS/Audio by Fintonlabs");
       #else
        return app;
       #endif
    }
    static juce::String versionOfApp(const juce::File& app) {
       #if JUCE_MAC
        return versionOf(app);
       #else
        return app.exists() ? app.getVersion() : juce::String();
       #endif
    }

    juce::Result enable() const {
        const auto from = self(), to = home();
        if (!isHome() && (!to.exists() || compareVersions(versionOfApp(to), ProjectInfo::versionString) < 0)) {
            if (const auto r = place(from, ProjectInfo::versionString, to); r.failed()) return r;
           #if JUCE_MAC // the player has already opened and approved this app; its copy must be able to run unattended
            run({"/usr/bin/xattr", "-dr", "com.apple.quarantine", to.getFullPathName()});
           #endif
        }
       #if JUCE_MAC
        juce::StringArray args{program(to).getFullPathName(), "--update"};
        if (test()) { args.addArray({"--root", at.root.getFullPathName(), "--feed", feed}); if (ignoreHosts) args.add("--ignore-hosts"); }
        juce::String list; for (const auto& a : args) list << "<string>" << a.replace("&", "&amp;").replace("<", "&lt;") << "</string>";
        const auto plist = agent();
        plist.create();
        plist.replaceWithText("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                              "<plist version=\"1.0\"><dict>\n<key>Label</key><string>" + label() + "</string>\n"
                              "<key>ProgramArguments</key><array>" + list + "</array>\n"
                              "<key>RunAtLoad</key><true/>\n<key>StartInterval</key><integer>14400</integer>\n<key>ProcessType</key><string>Background</string>\n<key>LowPriorityIO</key><true/>\n</dict></plist>\n");
        run({"/bin/launchctl", "bootout", domain() + "/" + label()}); // not loaded yet is fine
        return run({"/bin/launchctl", "bootstrap", domain(), plist.getFullPathName()}) ? juce::Result::ok() : juce::Result::fail("Automatic updates could not be switched on.");
       #else
        if (test()) return juce::Result::ok();
        to.createShortcut("Audio by Fintonlabs", juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory).getChildFile("Microsoft/Windows/Start Menu/Programs/Audio by Fintonlabs.lnk"));
        return run({"schtasks", "/create", "/f", "/tn", "Fintonlabs audio updates", "/sc", "hourly", "/mo", "4", "/rl", "highest", "/tr", "\"" + to.getFullPathName() + "\" --update"})
                   ? juce::Result::ok() : juce::Result::fail("Automatic updates could not be switched on.");
       #endif
    }
    void disable() const {
       #if JUCE_MAC
        run({"/bin/launchctl", "bootout", domain() + "/" + label()}); agent().deleteFile();
       #else
        if (!test()) run({"schtasks", "/delete", "/f", "/tn", "Fintonlabs audio updates"});
       #endif
    }

private:
   #if JUCE_MAC
    static juce::String domain() { return "gui/" + juce::String((int) getuid()); }
    juce::File agent() const { return (test() ? at.root : juce::File::getSpecialLocation(juce::File::userHomeDirectory)).getChildFile("Library/LaunchAgents").getChildFile(label() + ".plist"); }
   #endif
};

inline void tell(const juce::String& text) {
   #if JUCE_MAC
    run({"/usr/bin/osascript", "-e", "on run argv", "-e", "display notification (item 1 of argv) with title \"Audio by Fintonlabs\"", "-e", "end run", text});
   #else
    juce::ignoreUnused(text);
   #endif
}

// One unattended run: bring installed plug-ins up to date. Never adds one, never asks, and waits for another time if music software is open.
inline int updateInBackground(const Places& at, const juce::String& base, bool ignoreHosts) {
    Settings settings(at);
    const bool test = at.root != juce::File();
    if (!settings.autoUpdate()) return 0;
    juce::InterProcessLock lock("fintonlabs-installer");
    if (!lock.enter(0)) return 0; // the app is open and busy
    Feed feed; feed.base = base;
    if (const auto r = feed.load(settings.serial()); r.failed()) { settings.log(r.getErrorMessage()); return 1; }
    settings.set("serial", feed.serial);
    juce::StringArray done; int failures = 0;
    for (const auto& p : feed.products) {
        juce::String had; // the oldest copy this app put in place; hand-placed copies elsewhere are left for the window to sort out
        for (const auto& f : p.files) if (const auto v = versionOf(at.target(f)); v.isNotEmpty() && v != "unknown" && (had.isEmpty() || compareVersions(v, had) < 0)) had = v;
        if (had.isEmpty() || compareVersions(had, p.version) >= 0) continue;
        if (const auto host = openHost(); host.isNotEmpty() && !ignoreHosts) { settings.log(p.name + " " + p.version + " is waiting for " + host + " to close"); return 0; }
        const auto r = install(feed, p, at, false, [](juce::int64, juce::int64) { return true; });
        settings.log(r.wasOk() ? p.name + " updated from " + had + " to " + p.version : p.name + ": " + r.getErrorMessage());
        if (r.wasOk()) done.add(p.name + " " + p.version); else ++failures;
    }
    const Background own{at, base, ignoreHosts};
    if (feed.app.file.isNotEmpty() && own.isHome() && compareVersions(ProjectInfo::versionString, feed.app.version) < 0) { // and this app
        TempFolder temp; auto r = fetch(feed, feed.app, temp.dir, [](juce::int64, juce::int64) { return true; });
        if (r.wasOk()) r = place(temp.dir.getChildFile(feed.app.files[0]), feed.app.version, own.home());
        settings.log(r.wasOk() ? "This app updated to " + feed.app.version : r.getErrorMessage());
    }
    if (!done.isEmpty() && !test) tell("Updated " + done.joinIntoString(", ") + ". Rescan plug-ins if your music software does not show it.");
    return failures;
}

} // namespace fl
