// MIT License - Copyright (c) fintonlabs.com
// Audio by Fintonlabs: one small window that installs the plug-ins, and the command line behind it.
#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"
#include <JuceHeader.h>
#include "Updater.h"

namespace fl {

// ---- look: warm paper, one amber accent, Archivo throughout ----
namespace col {
const juce::Colour paper{0xfffaf7f1}, line{0xffe2dacd}, ink{0xff2b211a}, quiet{0xff74675b}, amber{0xffb0530a}, amberDown{0xff8f4207}, good{0xff2f6b4f}, bad{0xffa3281b}, off{0xffcfc4b5};
}
inline juce::FontOptions text(float size, bool strong = false) {
    static const auto a = juce::Typeface::createSystemTypefaceFor(BinaryData::ArchivoText_ttf, BinaryData::ArchivoText_ttfSize), b = juce::Typeface::createSystemTypefaceFor(BinaryData::ArchivoStrong_ttf, BinaryData::ArchivoStrong_ttfSize);
    return juce::FontOptions(strong ? b : a).withHeight(size);
}

struct Look : juce::LookAndFeel_V4 {
    Look() {
        setColour(juce::ResizableWindow::backgroundColourId, col::paper);
        setColour(juce::AlertWindow::backgroundColourId, col::paper); setColour(juce::AlertWindow::textColourId, col::ink); setColour(juce::AlertWindow::outlineColourId, col::line);
        setColour(juce::HyperlinkButton::textColourId, col::amber); setColour(juce::ScrollBar::thumbColourId, col::off);
    }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return text(15, true); }
    juce::Font getAlertWindowTitleFont() override { return text(19, true); }
    juce::Font getAlertWindowMessageFont() override { return text(15); }
    juce::Font getAlertWindowFont() override { return text(15); }
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override {
        const auto r = b.getLocalBounds().toFloat().reduced(1); const bool main = b.getProperties()["main"];
        if (main) { g.setColour(!b.isEnabled() ? col::off : down || over ? col::amberDown : col::amber); g.fillRoundedRectangle(r, 6); }
        else { g.setColour(over ? col::line.withAlpha(0.6f) : juce::Colours::transparentBlack); g.fillRoundedRectangle(r, 6); g.setColour(col::off); g.drawRoundedRectangle(r.reduced(0.5f), 6, 1); }
        if (b.hasKeyboardFocus(true)) { g.setColour(col::ink); g.drawRoundedRectangle(r.reduced(main ? 2.5f : 0.5f), main ? 4.0f : 6.0f, main ? 1.0f : 2.0f); }
    }
    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        g.setFont(text(15, true)); g.setColour(b.getProperties()["main"] ? juce::Colours::white : b.isEnabled() ? col::ink : col::quiet);
        g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override {
        const juce::Rectangle<float> box(1, (float) b.getHeight() / 2 - 9, 18, 18);
        const bool on = b.getToggleState();
        g.setColour(!b.isEnabled() ? col::line : on ? col::amber : juce::Colours::white); g.fillRoundedRectangle(box, 4);
        g.setColour(!b.isEnabled() ? col::off : on ? col::amber : over ? col::ink : col::quiet); g.drawRoundedRectangle(box.reduced(0.5f), 4, 1);
        if (on) { juce::Path tick; tick.startNewSubPath(box.getX() + 4.5f, box.getCentreY()); tick.lineTo(box.getX() + 8, box.getBottom() - 5); tick.lineTo(box.getRight() - 4, box.getY() + 5); g.setColour(b.isEnabled() ? juce::Colours::white : col::quiet); g.strokePath(tick, juce::PathStrokeType(2)); }
        if (b.hasKeyboardFocus(true)) { g.setColour(col::ink); g.drawRoundedRectangle(box.expanded(3).withTrimmedLeft(2), 5, 1.5f); }
        if (!b.getProperties()["bare"]) { g.setFont(text(15)); g.setColour(b.isEnabled() ? col::ink : col::quiet); g.drawText(b.getButtonText(), b.getLocalBounds().withTrimmedLeft(28), juce::Justification::centredLeft); }
    }
};

// ---- the work, away from the window ----
struct Job : juce::Thread {
    struct Row { Product p; Installed now; bool samplesMissing = false; };
    enum class Phase { loading, offline, ready, working, done };

    Job(Places a, juce::String b, bool ignore) : Thread("installer"), at(std::move(a)), base(std::move(b)), ignoreHosts(ignore) { startThread(); }
    ~Job() override { stop = true; stopThread(30000); }

    void run() override {
        if (task == Task::load) load(); else if (task == Task::install) work(); else if (task == Task::remove) remove();
    }
    void begin(int t) { if (isThreadRunning()) waitForThreadToExit(5000); task = (Task) t; stop = false; startThread(); }
    void reload() { set(Phase::loading, {}); begin(0); }
    void install(juce::StringArray ids, bool samples, bool keepCurrent) { wanted = std::move(ids); wantSamples = samples; wantUpdates = keepCurrent; set(Phase::working, "Starting"); begin(1); }
    void removeOne(const juce::String& id) { wanted = {id}; set(Phase::working, "Removing"); begin(2); }

    Phase phase() const { const juce::ScopedLock l(lock); return now; }
    juce::String message() const { const juce::ScopedLock l(lock); return said; }
    std::vector<Row> rows() const { const juce::ScopedLock l(lock); return list; }
    bool failed() const { return bad; }

    std::atomic<double> progress{0};
    std::atomic<bool> stop{false};
    std::atomic<int> changes{0};
    const Places at;

private:
    enum class Task { load, install, remove };
    void set(Phase p, const juce::String& m, bool isBad = false) { { const juce::ScopedLock l(lock); now = p; said = m; } bad = isBad; ++changes; }
    void survey() {
        std::vector<Row> r; for (const auto& p : feed.products) r.push_back({p, look(p, at), p.samples && !Samples::present(at)});
        const juce::ScopedLock l(lock); list = std::move(r);
    }
    void load() {
        Settings s(at); feed.base = base;
        if (const auto r = feed.load(s.serial()); r.failed()) { set(Phase::offline, r.getErrorMessage(), true); return; }
        s.set("serial", feed.serial); survey(); set(Phase::ready, {});
    }
    void work() {
        juce::InterProcessLock only("fintonlabs-installer");
        if (!only.enter(20000)) { set(Phase::ready, "An automatic update is running. Try again in a minute.", true); return; }
        if (const auto host = openHost(); host.isNotEmpty() && !ignoreHosts) { set(Phase::ready, host + " is open. Save your work and quit it, then install.", true); return; }
        juce::StringArray done, problems; int n = 0;
        for (const auto& p : feed.products) {
            if (!wanted.contains(p.id) || stop) continue;
            set(Phase::working, "Installing " + p.name);
            const auto r = fl::install(feed, p, at, true, [&](juce::int64 d, juce::int64 t) { progress = (n + (double) d / (double) juce::jmax<juce::int64>(1, t)) / wanted.size(); return !stop; });
            if (r.wasOk()) done.add(p.name); else if (!stop) problems.add(r.getErrorMessage());
            ++n;
        }
        if (wantSamples && !stop) {
            bool wasUnpacking = false; set(Phase::working, "Downloading the piano samples for Struay"); progress = 0;
            const auto r = Samples::fetch(at, [&](int v, bool unpacking) { if (unpacking != wasUnpacking) { wasUnpacking = true; set(Phase::working, "Unpacking the piano samples"); } progress = unpacking ? v / 100.0 : juce::jmin(1.0, v / 715.0); return !stop; });
            if (r.wasOk()) done.add("the piano samples"); else if (!stop) problems.add(r.getErrorMessage());
        }
       #if JUCE_MAC
        if (!done.isEmpty() && at.root == juce::File()) fl::run({"/usr/bin/killall", "-9", "AudioComponentRegistrar"}); // makes Logic notice new Audio Units
       #endif
        if (at.root == juce::File()) { Settings(at).set("autoUpdate", wantUpdates); const Background own{at, base, false}; if (!wantUpdates) own.disable(); else if (const auto r = own.enable(); r.failed()) problems.add(r.getErrorMessage()); }
        survey();
        if (!problems.isEmpty()) set(Phase::done, problems.joinIntoString(" "), true);
        else if (stop) set(Phase::ready, done.isEmpty() ? "Stopped. Nothing was changed." : "Stopped. Installed " + done.joinIntoString(", ") + ".");
        else set(Phase::done, done.isEmpty() ? "Saved." : "Installed. Open your music software and rescan plug-ins.");
    }
    void remove() {
        if (const auto host = openHost(); host.isNotEmpty() && !ignoreHosts) { set(Phase::ready, host + " is open. Quit it, then remove.", true); return; }
        juce::Array<juce::File> files; juce::String name;
        for (const auto& p : feed.products) if (wanted.contains(p.id)) { name = p.name; for (const auto& f : p.files) files.add(at.target(f)); files.addArray(look(p, at).shared); }
        const auto r = takeAway(files, true); survey();
        set(Phase::ready, r.wasOk() ? name + " is in the Trash." : r.getErrorMessage(), r.failed());
    }

    juce::CriticalSection lock;
    Phase now = Phase::loading; juce::String said; std::vector<Row> list; std::atomic<bool> bad{false};
    Task task = Task::load; juce::StringArray wanted; bool wantSamples = false, wantUpdates = true;
    Feed feed; juce::String base; bool ignoreHosts;
};

// ---- one plug-in in the list ----
struct RowView : juce::Component {
    static constexpr int height = 84;
    RowView() {
        tick.getProperties().set("bare", true); addAndMakeVisible(tick);
        remove.setButtonText("Remove"); addChildComponent(remove);
        addMouseListener(this, false); // a click anywhere on the row ticks it
    }
    void show(const Job::Row& r, bool first) {
        row = r; const auto id = r.p.id;
        for (const auto& t : {std::tuple{"tenet", BinaryData::thumbtenet_jpg, BinaryData::thumbtenet_jpgSize}, std::tuple{"sawhenge", BinaryData::thumbsawhenge_jpg, BinaryData::thumbsawhenge_jpgSize},
                              std::tuple{"struay", BinaryData::thumbstruay_jpg, BinaryData::thumbstruay_jpgSize}, std::tuple{"dark-creatures", BinaryData::thumbdarkcreatures_jpg, BinaryData::thumbdarkcreatures_jpgSize},
                              std::tuple{"lothlorien", BinaryData::thumblothlorien_jpg, BinaryData::thumblothlorien_jpgSize}, std::tuple{"amen", BinaryData::thumbamen_jpg, BinaryData::thumbamen_jpgSize},
                              std::tuple{"headcase", BinaryData::thumbheadcase_jpg, BinaryData::thumbheadcase_jpgSize},
                              std::tuple{"windscale", BinaryData::thumbwindscale_jpg, BinaryData::thumbwindscale_jpgSize},
                              std::tuple{"minim", BinaryData::thumbminim_jpg, BinaryData::thumbminim_jpgSize},
                              std::tuple{"kickass", BinaryData::thumbkickass_jpg, BinaryData::thumbkickass_jpgSize},
                              std::tuple{"clinkey", BinaryData::thumbclinkey_jpg, BinaryData::thumbclinkey_jpgSize}})
            if (id == std::get<0>(t)) thumb = juce::ImageCache::getFromMemory(std::get<1>(t), std::get<2>(t));
        const bool current = r.now.current(r.p);
        if (first) tick.setToggleState(!current, juce::dontSendNotification); else if (current) tick.setToggleState(false, juce::dontSendNotification);
        tick.setEnabled(!current); tick.setTitle(r.p.name); tick.setButtonText(r.p.name); tick.setDescription(status());
        remove.setVisible(r.now.version.isNotEmpty()); remove.setTitle("Remove " + r.p.name); repaint();
    }
    juce::String status() const {
        const auto& v = row.now.version;
        if (row.now.current(row.p)) return "Version " + v + ", up to date";
        if (!row.now.old.isEmpty()) return "Version " + row.p.version + ", replaces " + row.now.old[0].getFileNameWithoutExtension();
        if (v.isEmpty()) return "Version " + row.p.version;
        if (!row.now.complete || v == "unknown") return "Version " + row.p.version + ", completes what is installed";
        if (compareVersions(v, row.p.version) >= 0) return "Version " + v + ", an older copy needs clearing";
        return "Version " + v + " installed, " + row.p.version + " available";
    }
    void paint(juce::Graphics& g) override {
        g.setColour(col::line); g.fillRect(0, getHeight() - 1, getWidth(), 1);
        const auto pic = juce::Rectangle<int>(36, 9, 104, 65);
        if (thumb.isValid()) { juce::Graphics::ScopedSaveState s(g); juce::Path clip; clip.addRoundedRectangle(pic, 4); g.reduceClipRegion(clip); g.setImageResamplingQuality(juce::Graphics::highResamplingQuality); g.drawImage(thumb, pic.toFloat(), juce::RectanglePlacement::fillDestination); }
        const int x = 160, w = getWidth() - x - 100;
        g.setColour(col::ink); g.setFont(text(18, true)); g.drawText(row.p.name, x, 9, w, 22, juce::Justification::centredLeft);
        g.setFont(text(15)); g.drawText(row.p.blurb, x, 31, w, 20, juce::Justification::centredLeft);
        g.setColour(row.now.current(row.p) ? col::good : col::quiet); g.setFont(text(14)); g.drawText(status(), x, 53, w, 18, juce::Justification::centredLeft);
    }
    void resized() override { tick.setBounds(0, 0, 30, getHeight()); remove.setBounds(getWidth() - 86, 26, 84, 30); }
    void focusOfChildComponentChanged(FocusChangeType) override { // tabbing to a row that is scrolled away brings it into view
        if (auto* v = findParentComponentOfClass<juce::Viewport>(); v != nullptr && hasKeyboardFocus(true))
            v->setViewPosition(0, juce::jlimit(juce::jmax(0, getBottom() - v->getViewHeight()), getY(), v->getViewPositionY()));
    }
    void mouseUp(const juce::MouseEvent& e) override { if (e.eventComponent == this && tick.isEnabled() && isEnabled() && e.mouseWasClicked()) tick.triggerClick(); }
    juce::ToggleButton tick; juce::TextButton remove; juce::Image thumb; Job::Row row;
};

struct Panel : juce::Component, juce::Timer {
    Panel(Places at, const juce::String& base, bool ignoreHosts, int tallest) : job(at, base, ignoreHosts), maxHeight(tallest) {
        setLookAndFeel(&look);
        shelf.setViewedComponent(&list, false); shelf.setScrollBarsShown(true, false); shelf.setScrollBarThickness(10); addAndMakeVisible(shelf);
        for (auto* b : {&go, &about}) addAndMakeVisible(b);
        go.getProperties().set("main", true); about.setButtonText("About"); about.setTitle("About this app");
        about.onClick = [this] { showAbout(); };
        go.onClick = [this] { press(); };
        samples.setButtonText("Download the piano samples Struay plays (720 MB)"); samples.setToggleState(true, juce::dontSendNotification); addChildComponent(samples);
        keep.setButtonText("Keep my plug-ins up to date automatically"); keep.setToggleState(Settings(at).autoUpdate(), juce::dontSendNotification); addAndMakeVisible(keep);
        for (auto* t : {&samples, &keep}) t->onClick = [this] { refresh(); };
        fit(11); startTimerHz(20); refresh();
    }
    ~Panel() override { setLookAndFeel(nullptr); }

    void timerCallback() override {
        if (const int c = job.changes; c != seen) { seen = c; refresh(); }
        if (job.phase() == Job::Phase::working) repaint(footer());
    }
    void fit(int count) { setSize(720, juce::jlimit(420, juce::jmax(420, maxHeight), 80 + count * RowView::height + below)); } // smaller screens scroll the list
    void refresh() {
        const auto phase = job.phase(); const auto found = job.rows(); const bool busy = phase == Job::Phase::working;
        while (rows.size() < (int) found.size()) {
            auto* r = rows.add(new RowView()); list.addAndMakeVisible(r); r->tick.onClick = [this] { refresh(); };
            r->remove.onClick = [this, r] {
                const auto id = r->row.p.id;
                juce::AlertWindow::showAsync(juce::MessageBoxOptions().withTitle("Remove " + r->row.p.name + "?").withMessage("Projects that use it will not find it until you install it again.").withButton("Remove", 1).withButton("Keep it", 0).withAssociatedComponent(this),
                                             [this, id](int choice) { if (choice == 1) job.removeOne(id); });
            };
        }
        if (rows.size() > 0) fit(rows.size());
        int ticked = 0; bool pianoMissing = false, struay = false;
        for (int i = 0; i < rows.size() && i < (int) found.size(); ++i) {
            rows[i]->show(found[(size_t) i], !shown); rows[i]->setEnabled(!busy); if (busy) rows[i]->tick.setEnabled(false);
            rows[i]->remove.setEnabled(!busy);
            const bool on = rows[i]->tick.getToggleState(); ticked += on;
            if (found[(size_t) i].samplesMissing) { pianoMissing = true; struay = on || found[(size_t) i].now.version.isNotEmpty(); }
        }
        if (!found.empty()) shown = true;
        samples.setVisible(pianoMissing && struay); samples.setEnabled(!busy); keep.setEnabled(!busy);
        const bool piano = samples.isVisible() && samples.getToggleState(), change = keep.getToggleState() != Settings(job.at).autoUpdate();
        go.setEnabled(true);
        if (busy) go.setButtonText(job.stop ? "Stopping" : "Stop");
        else if (phase == Job::Phase::offline) go.setButtonText("Try again");
        else if (phase == Job::Phase::loading) { go.setButtonText("Install"); go.setEnabled(false); }
        else if (ticked > 0) go.setButtonText(ticked == 1 ? "Install 1 plug-in" : "Install " + juce::String(ticked) + " plug-ins");
        else if (piano) go.setButtonText("Download samples");
        else if (change) go.setButtonText("Save");
        else go.setButtonText("Close");
        resized(); repaint();
    }
    void press() {
        const auto phase = job.phase();
        if (phase == Job::Phase::working) { job.stop = true; refresh(); return; }
        if (phase == Job::Phase::offline) { job.reload(); return; }
        if (go.getButtonText() == "Close") { juce::JUCEApplicationBase::quit(); return; }
        juce::StringArray ids; for (auto* r : rows) if (r->tick.getToggleState()) ids.add(r->row.p.id);
        job.install(ids, samples.isVisible() && samples.getToggleState(), keep.getToggleState());
    }
    juce::Rectangle<int> footer() const { return getLocalBounds().removeFromBottom(84); }
    void paint(juce::Graphics& g) override {
        g.fillAll(col::paper);
        g.setColour(col::ink); g.setFont(text(26, true)); g.drawText("Audio by Fintonlabs", 32, 24, 420, 32, juce::Justification::centredLeft);
        g.setColour(col::line); g.fillRect(32, 79, getWidth() - 64, 1);
        const auto phase = job.phase();
        if (rows.isEmpty()) { g.setColour(phase == Job::Phase::offline ? col::bad : col::quiet); g.setFont(text(16)); g.drawFittedText(phase == Job::Phase::offline ? job.message() : "Looking for your plug-ins", 32, 100, getWidth() - 64, 60, juce::Justification::topLeft, 3); return; }
        auto f = footer().reduced(32, 0); f.removeFromRight(200);
        const bool busy = phase == Job::Phase::working; const auto m = job.message();
        g.setFont(text(15)); g.setColour(job.failed() ? col::bad : phase == Job::Phase::done ? col::good : col::quiet);
        const auto idle = "Installs for you on this " + juce::String(juce::String(Feed::platform) == "mac" ? "Mac" : "PC") + ". Close your music software first.";
        g.drawFittedText(m.isEmpty() ? idle : m, f.removeFromTop(busy ? 48 : 84), juce::Justification::centredLeft, 3, 1.0f);
        if (busy) { const auto bar = f.removeFromTop(6).toFloat(); g.setColour(col::line); g.fillRoundedRectangle(bar, 3); g.setColour(col::amber); g.fillRoundedRectangle(bar.withWidth(juce::jmax(6.0f, bar.getWidth() * (float) juce::jlimit(0.0, 1.0, job.progress.load()))), 3); }
    }
    void resized() override {
        about.setBounds(getWidth() - 32 - 84, 26, 84, 30);
        const int all = rows.size() * RowView::height, room = juce::jmin(all, getHeight() - 80 - below), w = getWidth() - 64 - (all > room ? 16 : 0);
        shelf.setBounds(32, 80, getWidth() - 64, room); list.setSize(w, all);
        int y = 0; for (auto* r : rows) { r->setBounds(0, y, w, RowView::height); y += RowView::height; }
        y = 80 + room + 14; keep.setBounds(32, y, 420, 26); y += 30; samples.setBounds(32, y, 480, 26);
        go.setBounds(getWidth() - 32 - 184, getHeight() - 84 + 20, 184, 44);
    }
    void showAbout() {
        struct Box : juce::Component {
            Box() : site("Made by FintonLabs", juce::URL("https://fintonlabs.com")) { addAndMakeVisible(site); site.setFont(text(15, true), false, juce::Justification::centredLeft); site.setBounds(24, 58, 170, 24); setSize(400, 214); }
            void paint(juce::Graphics& g) override {
                g.fillAll(col::paper); g.setColour(col::ink); g.setFont(text(18, true)); g.drawText("Audio by Fintonlabs " + juce::String(ProjectInfo::versionString), 24, 22, 350, 26, juce::Justification::centredLeft);
                g.setColour(col::quiet); g.setFont(text(14)); g.drawFittedText("Piano samples for Struay: Salamander Grand Piano by Alexander Holm, CC BY 3.0.\nTypeface: Archivo, SIL Open Font License.\nBuilt with JUCE. Update signatures: Monocypher.", 24, 96, 352, 96, juce::Justification::topLeft, 6, 1.0f);
            }
            juce::HyperlinkButton site;
        };
        juce::DialogWindow::LaunchOptions o; o.content.setOwned(new Box()); o.content->setLookAndFeel(&look); o.dialogTitle = "About"; o.dialogBackgroundColour = col::paper; o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = true; o.resizable = false; o.componentToCentreAround = this; o.launchAsync();
    }

    static constexpr int below = 14 + 60 + 84; // the two options and the footer
    Look look; Job job; int maxHeight; juce::Component list; juce::Viewport shelf; juce::OwnedArray<RowView> rows; juce::TextButton go, about; juce::ToggleButton samples, keep; int seen = -1; bool shown = false;
};

// ---- command line: used by the background check and by the tests ----
struct Options { Places at = Places::standard(); juce::String base = Feed::standardBase; bool ignoreHosts = false; juce::String snapshot; juce::StringArray install; int height = 0; bool update = false, list = false, samples = false, enable = false, disable = false; };
inline Options parse(const juce::StringArray& a) {
    Options o; auto value = [&](const char* k) { const int i = a.indexOf(k); return i >= 0 && i + 1 < a.size() ? a[i + 1].unquoted() : juce::String(); };
    if (const auto r = value("--root"); r.isNotEmpty()) { o.at.root = juce::File(r); o.at.shared = o.at.root.getChildFile("Shared"); o.ignoreHosts = a.contains("--ignore-hosts"); }
    if (const auto f = value("--feed"); f.isNotEmpty()) o.base = f;
    o.install = juce::StringArray::fromTokens(value("--install"), ",", ""); o.snapshot = value("--snapshot"); o.height = value("--height").getIntValue();
    o.update = a.contains("--update"); o.list = a.contains("--list"); o.samples = a.contains("--samples"); o.enable = a.contains("--enable"); o.disable = a.contains("--disable");
    return o;
}
inline int commandLine(const Options& o) {
    if (o.update) return updateInBackground(o.at, o.base, o.ignoreHosts);
    if (o.disable) { Background{o.at, o.base, o.ignoreHosts}.disable(); return 0; }
    if (o.enable) { const auto r = Background{o.at, o.base, o.ignoreHosts}.enable(); if (r.failed()) std::printf("%s\n", r.getErrorMessage().toRawUTF8()); return r.failed(); }
    Feed feed; feed.base = o.base; Settings s(o.at);
    if (const auto r = feed.load(s.serial()); r.failed()) { std::printf("%s\n", r.getErrorMessage().toRawUTF8()); return 1; }
    int bad = 0;
    if (!o.install.isEmpty()) if (const auto host = openHost(); host.isNotEmpty() && !o.ignoreHosts) { std::printf("%s is open\n", host.toRawUTF8()); return 1; }
    for (const auto& p : feed.products) {
        if (o.install.contains(p.id)) if (const auto r = install(feed, p, o.at, false, [](juce::int64, juce::int64) { return true; }); r.failed()) { std::printf("%s\n", r.getErrorMessage().toRawUTF8()); ++bad; }
        const auto n = look(p, o.at); std::printf("%-16s feed %s  installed %s  %s\n", p.id.toRawUTF8(), p.version.toRawUTF8(), n.version.isEmpty() ? "-" : n.version.toRawUTF8(), n.current(p) ? "current" : "not current");
    }
    if (o.samples) {
        const auto r = Samples::fetch(o.at, [](int, bool) { return true; });
        std::printf("%s\n", r.wasOk() ? "samples in place" : r.getErrorMessage().toRawUTF8()); bad += r.failed();
    }
    return bad;
}

struct App : juce::JUCEApplication {
    const juce::String getApplicationName() override { return ProjectInfo::projectName; }
    const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise(const juce::String&) override {
        const auto o = parse(getCommandLineParameterArray());
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const int screen = (display != nullptr ? display->userBounds.getHeight() : 800) - 48; // room for the title bar
        window = std::make_unique<Window>(new Panel(o.at, o.base, o.ignoreHosts, o.height > 0 ? o.height : screen));
        if (o.snapshot.isNotEmpty()) juce::Timer::callAfterDelay(1800, [this, o] { // for checking the design without a screen
            auto* c = window->getContentComponent(); const auto image = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
            juce::File f(o.snapshot); f.deleteFile(); if (auto out = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream(image, *out);
            quit();
        });
    }
    void shutdown() override { window.reset(); }
    void systemRequestedQuit() override { quit(); }
    struct Window : juce::DocumentWindow {
        explicit Window(juce::Component* c) : DocumentWindow("Audio by Fintonlabs", col::paper, closeButton | minimiseButton) { setUsingNativeTitleBar(true); setContentOwned(c, true); setResizable(false, false); centreWithSize(getWidth(), getHeight()); setVisible(true); }
        void closeButtonPressed() override { juce::JUCEApplicationBase::quit(); }
    };
    std::unique_ptr<Window> window;
};

} // namespace fl

JUCE_CREATE_APPLICATION_DEFINE(fl::App)

JUCE_MAIN_FUNCTION {
   #if JUCE_WINDOWS
    const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
   #else
    juce::StringArray args; for (int i = 1; i < argc; ++i) args.add(juce::String::fromUTF8(argv[i]));
   #endif
    if (const auto o = fl::parse(args); o.update || o.list || o.samples || o.enable || o.disable || !o.install.isEmpty()) return fl::commandLine(o);
    juce::JUCEApplicationBase::createInstance = &juce_CreateApplication;
    return juce::JUCEApplicationBase::main(JUCE_MAIN_FUNCTION_ARGS);
}
