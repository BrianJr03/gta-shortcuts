#include "core/body_view.hpp"

#include "core/body_menu.hpp"
#include "core/html.hpp"
#include "ol/gfx.hpp"
#include "ol/log.hpp"

namespace ol {

namespace {

constexpr uint32_t teal = 0x5FC9DA;
constexpr uint32_t white = 0xFFFFFF;
constexpr uint32_t grey = 0xC8C8C8;

/* In units of the stage, which is 3840 by 2160 on any TV. */
constexpr float width = 1060.0F;
constexpr float left = stageWidth - 96.0F - width;
constexpr float titleHeight = 116.0F;
constexpr float rowHeight = 82.0F;
constexpr float footerHeight = 190.0F;
constexpr float padding = 32.0F;

class MenuObjects {
  public:
    bool prepare(uint64_t now);
    bool prepareRows(int32_t count);
    void draw(const BodyPage &page);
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
    void write(const gfx::Text &text, const Box &box, Align align, const TextSpan &span) const;
    void drawRow(const BodyRow &row, int32_t index, float top, bool isSelected) const;

    gfx::Object root_;
    gfx::Object panel_;
    gfx::Shape sheet_;
    gfx::TextShadow shadow_;
    gfx::Text title_;
    gfx::Text hint_;
    gfx::Text lines_[2];
    gfx::Text names_[BodyPage::mostRows];
    gfx::Text values_[BodyPage::mostRows];
    int32_t made_ = 0;
    int32_t used_ = 0;
    bool isReady_ = false;
    bool isHidden_ = false;
    uint32_t failures_ = 0;
    uint64_t retryAt_ = 0;
};

MenuObjects objects;

bool MenuObjects::prepare(uint64_t now) {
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
        log("the body menu is in the HUD");
        return true;
    }
    const uint32_t failures = failures_ + 1;
    forget();
    failures_ = failures;
    retryAt_ = now + pause;
    return false;
}

bool MenuObjects::build() {
    if (!root_.openRoot() || !panel_.create("flash.display.Sprite") || !shadow_.create()) {
        log("could not make the body menu's panel");
        return false;
    }
    panel_.setVisible(false);
    isHidden_ = true;
    if (!sheet_.create(panel_) || !title_.create(panel_, shadow_) || !hint_.create(panel_, shadow_) ||
        !lines_[0].create(panel_, shadow_) || !lines_[1].create(panel_, shadow_)) {
        log("could not make the body menu's texts");
        return false;
    }
    return root_.addChild(panel_);
}

/* A few on each render. */
bool MenuObjects::prepareRows(int32_t count) {
    constexpr int32_t mostAtOnce = 4;
    for (int32_t i = 0; i < mostAtOnce && made_ < count; i++) {
        if (!names_[made_].create(panel_, shadow_) || !values_[made_].create(panel_, shadow_)) {
            return false;
        }
        made_++;
    }
    return made_ >= count;
}

void MenuObjects::write(const gfx::Text &text, const Box &box, Align align, const TextSpan &span) const {
    char html[htmlCapacity];
    TextWriter out(html);
    writeHtmlLine(out, align, {&span, 1});
    if (out.isFull() || span.text[0] == '\0') {
        text.setVisible(false);
        return;
    }
    text.place(html, box);
}

void MenuObjects::drawRow(const BodyRow &row, int32_t index, float top, bool isSelected) const {
    if (isSelected) {
        sheet_.drawRound({.x = left + 12.0F, .y = top, .width = width - 24.0F, .height = rowHeight - 4.0F}, 10.0F, teal, 0.22);
    }
    const Box line = {.x = left + padding, .y = top + (row.isSlider ? 4.0F : 14.0F), .width = width - (padding * 2.0F), .height = 60.0F};
    write(names_[index], line, Align::Left, {.text = row.name, .size = 38, .color = isSelected ? white : grey});
    write(values_[index], line, Align::Right,
          {.text = row.opensPage ? ">" : row.value, .size = 38, .color = isSelected ? white : teal});
    if (row.isSlider) {
        const Box bar = {.x = line.x, .y = top + 62.0F, .width = line.width, .height = 6.0F};
        const float first = row.from < row.to ? row.from : row.to;
        const float last = row.from < row.to ? row.to : row.from;
        sheet_.drawRound(bar, 3.0F, white, 0.25);
        if (last > first) {
            sheet_.drawRound({.x = bar.x + (bar.width * first), .y = bar.y, .width = bar.width * (last - first), .height = bar.height},
                             0.0F, teal);
        }
        sheet_.drawRound({.x = bar.x + (bar.width * row.to) - 7.0F, .y = bar.y - 6.0F, .width = 14.0F, .height = 18.0F}, 6.0F, white);
    }
}

/* The game clears its display list every frame, so everything is set again on every render. */
void MenuObjects::draw(const BodyPage &page) {
    const int32_t count = page.count < made_ ? page.count : made_;
    const float height = titleHeight + (rowHeight * static_cast<float>(count)) + footerHeight;
    const float top = (stageHeight - height) * 0.5F;
    sheet_.clear();
    sheet_.drawRound({.x = left, .y = top, .width = width, .height = height}, 18.0F, 0x0A0F14, 0.85);
    sheet_.drawRound({.x = left, .y = top, .width = width, .height = 8.0F}, 0.0F, teal);
    write(title_, {.x = left + padding, .y = top + 26.0F, .width = width - (padding * 2.0F), .height = 80.0F}, Align::Left,
          {.text = page.title, .size = 50, .color = teal});
    for (int32_t i = 0; i < count; i++) {
        drawRow(page.rows[i], i, top + titleHeight + (rowHeight * static_cast<float>(i)), i == page.selected);
    }
    for (int32_t i = count; i < used_; i++) {
        names_[i].setVisible(false);
        values_[i].setVisible(false);
    }
    used_ = count;

    /* The text may need two lines. */
    constexpr int32_t mostLetters = 62;
    char first[mostLetters + 1];
    const auto length = static_cast<int32_t>(textLength(page.text));
    int32_t cut = length;
    if (length > mostLetters) {
        cut = mostLetters;
        while (cut > 0 && page.text[cut] != ' ') {
            cut--;
        }
        cut = cut == 0 ? mostLetters : cut;
    }
    copyText(first, sizeof first, page.text, static_cast<size_t>(cut));
    const float footer = top + height - footerHeight + 14.0F;
    const Box line = {.x = left + padding, .y = footer, .width = width - (padding * 2.0F), .height = 50.0F};
    write(lines_[0], line, Align::Left, {.text = first, .size = 31, .color = white});
    write(lines_[1], {.x = line.x, .y = line.y + 46.0F, .width = line.width, .height = line.height}, Align::Left,
          {.text = cut < length ? page.text + cut + (page.text[cut] == ' ' ? 1 : 0) : "", .size = 31, .color = white});
    write(hint_, {.x = line.x, .y = line.y + 108.0F, .width = line.width, .height = line.height}, Align::Left,
          {.text = page.hint, .size = 31, .color = grey});
    panel_.setVisible(true);
    isHidden_ = false;
}

} // namespace

void resetBodyView() {
    objects.forget();
}

void dropBodyView() {
    objects.forget();
}

void renderBodyMenu(uint64_t now) {
    /* Nothing is put into the HUD before the menu is opened for the first time. */
    if (!isBodyMenuOpen()) {
        objects.hide();
    } else if (objects.prepare(now) && objects.prepareRows(bodyPage().count)) {
        objects.draw(bodyPage());
    }
}

} // namespace ol
