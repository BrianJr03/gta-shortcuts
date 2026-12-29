#include "core/note_view.hpp"

#include "core/html.hpp"
#include "ol/gfx.hpp"
#include "ol/log.hpp"

namespace ol {

namespace {

constexpr uint32_t pink = 0xFF8CBF;
constexpr uint32_t white = 0xFFFFFF;
constexpr uint32_t grey = 0xC8C8C8;
constexpr uint32_t gold = 0xFFDB8C;
constexpr uint32_t paleGold = 0xD8BC80;

/* In units of the stage, which is 3840 by 2160 on any TV, at a size of 100%. */
constexpr float left = 96.0F;
constexpr float normalWidth = 860.0F;
constexpr float widest = 1500.0F;
constexpr float mostHeight = stageHeight * 0.58F;
constexpr float rowHeight = 54.0F;
constexpr float titleHeight = 84.0F;
constexpr float padding = 28.0F;
constexpr float indent = 28.0F;
constexpr float gap = 48.0F; /* between a name and its buttons, at least */

struct Layout {
    Box box;
    float scale;
};

Layout layOut(const Note &note, float textWidth) {
    float scale = static_cast<float>(note.size) * 0.01F;
    const float height = titleHeight + (rowHeight * static_cast<float>(note.count)) + padding;
    if (height * scale > mostHeight) {
        scale = mostHeight / height;
    }
    float width = normalWidth * scale;
    if (textWidth > width) {
        width = textWidth;
    }
    if (width > widest) {
        width = widest;
    }
    const float middle = stageHeight * static_cast<float>(note.middle) * 0.01F;
    float top = middle - (height * scale * 0.5F);
    if (top < 0.0F) {
        top = 0.0F;
    }
    if (top + (height * scale) > stageHeight) {
        top = stageHeight - (height * scale);
    }
    return {.box = {.x = left, .y = top, .width = width, .height = height * scale}, .scale = scale};
}

void write(const gfx::Text &text, const Box &box, Align align, const TextSpan &span) {
    char html[htmlCapacity];
    TextWriter out(html);
    writeHtmlLine(out, align, {&span, 1});
    if (out.isFull()) { /* cut off, so no longer valid */
        text.setVisible(false);
        return;
    }
    text.place(html, box);
}

class NoteObjects {
  public:
    bool prepare(uint64_t now);
    /* Makes the texts that this many rows need, a few on each render. False until they are there. */
    bool prepareRows(int32_t count);
    void draw(const Note &note);
    void hide() {
        if (isReady_ && !isHidden_) {
            panel_.setVisible(false);
            isHidden_ = true;
        }
    }

    /* The objects are gone with their movie, so they are forgotten rather than released. */
    void forget() { __builtin_memset(static_cast<void *>(this), 0, sizeof *this); }

  private:
    bool build();
    void drawRow(const NoteRow &row, int32_t index, const Layout &layout);

    gfx::Object root_;
    gfx::Object panel_;
    gfx::Shape sheet_;
    gfx::TextShadow shadow_;
    gfx::Text title_;
    gfx::Text names_[Note::mostRows];
    gfx::Text buttons_[Note::mostRows];
    float neededWidth_ = 0.0F; /* by the texts, from the last time they were drawn */
    int32_t made_ = 0;         /* rows that have their texts */
    int32_t used_ = 0;         /* and that show something */
    bool isReady_ = false;
    bool isHidden_ = false;
    bool isFull_ = false; /* no more texts could be made */
    uint32_t failures_ = 0;
    uint64_t retryAt_ = 0;
};

NoteObjects objects;

bool NoteObjects::prepare(uint64_t now) {
    constexpr uint32_t mostTries = 20;
    constexpr uint64_t pause = 1'000'000;
    if (isReady_) {
        return true;
    }
    if (failures_ >= mostTries || now < retryAt_) {
        return false;
    }
    if (build()) {
        isReady_ = true;
        log("the note is in the HUD");
        return true;
    }
    const uint32_t failures = failures_ + 1;
    forget();
    failures_ = failures;
    retryAt_ = now + pause;
    return false;
}

bool NoteObjects::build() {
    if (!root_.openRoot() || !panel_.create("flash.display.Sprite") || !shadow_.create()) {
        log("could not make the note's panel");
        return false;
    }
    panel_.setVisible(false);
    isHidden_ = true;
    if (!sheet_.create(panel_) || !title_.create(panel_, shadow_)) {
        log("could not make the note's title");
        return false;
    }
    return root_.addChild(panel_);
}

bool NoteObjects::prepareRows(int32_t count) {
    constexpr int32_t mostAtOnce = 4;
    for (int32_t i = 0; i < mostAtOnce && made_ < count && !isFull_; i++) {
        if (names_[made_].create(panel_, shadow_) && buttons_[made_].create(panel_, shadow_)) {
            made_++;
        } else {
            isFull_ = true;
            log("could not make all of the note's rows");
        }
    }
    return made_ >= count || isFull_;
}

void NoteObjects::drawRow(const NoteRow &row, int32_t index, const Layout &layout) {
    const auto &[box, scale] = layout;
    const float inside = (padding + (row.below ? indent : 0.0F)) * scale;
    const auto size = static_cast<int32_t>((row.below ? 34.0F : 40.0F) * scale);
    const float line = (titleHeight + (rowHeight * static_cast<float>(index))) * scale;
    const float drop = ((rowHeight * scale) - (static_cast<float>(size) * 1.45F)) * 0.5F;
    const Box name = {.x = box.x + inside,
                      .y = box.y + line + drop,
                      .width = box.width - inside - (padding * scale),
                      .height = static_cast<float>(size) * 1.6F};
    write(names_[index], name, Align::Left, {.text = row.name, .size = size, .color = row.below ? grey : white});
    write(buttons_[index], name, Align::Right,
          {.text = row.buttons, .size = size, .color = row.below ? paleGold : gold});
    const float needed =
        inside + names_[index].textWidth() + (gap * scale) + buttons_[index].textWidth() + (padding * scale);
    if (needed > neededWidth_) {
        neededWidth_ = needed;
    }
}

/* The game clears its display list every frame, so everything is set again on every render. */
void NoteObjects::draw(const Note &note) {
    const int32_t count = note.count < made_ ? note.count : made_;
    const Layout layout = layOut(note, neededWidth_);
    const auto &[box, scale] = layout;
    neededWidth_ = 0.0F;
    sheet_.clear();
    sheet_.drawRound(box, 16.0F * scale, 0x0A0A12, 0.75);
    sheet_.drawRound({.x = box.x, .y = box.y, .width = 8.0F * scale, .height = box.height}, 0.0F, 0xFF599E);
    write(title_,
          {.x = box.x + (padding * scale), .y = box.y + (14.0F * scale), .width = box.width, .height = 70.0F * scale},
          Align::Left, {.text = "GTA SHORTCUTS", .size = static_cast<int32_t>(42.0F * scale), .color = pink});
    for (int32_t i = 0; i < count; i++) {
        drawRow(note.rows[i], i, layout);
    }
    for (int32_t i = count; i < used_; i++) {
        names_[i].setVisible(false);
        buttons_[i].setVisible(false);
    }
    used_ = count;
    panel_.setVisible(true);
    isHidden_ = false;
}

} // namespace

void resetNoteView() {
    gfx::init();
    objects.forget();
}

void dropNoteView() {
    objects.forget();
}

void renderNote(const Note &note, bool isShown, uint64_t now) {
    /* Nothing is put into the HUD before it is asked for. */
    if (!isShown || note.count == 0) {
        objects.hide();
    } else if (objects.prepare(now) && objects.prepareRows(note.count)) {
        objects.draw(note);
    }
}

} // namespace ol
