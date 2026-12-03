#include "shell/ui/AuraStatusCapsuleWidget.hpp"
#include <txui/render/FontMetrics.hpp>
#include <ctime>
#include <cstring>
#include <cmath>

namespace tinexus::shell {

namespace {
    constexpr txui::Color CAPSULE_BG    { 36,  40,  54, 245};
    constexpr txui::Color CAPSULE_RIM   {255, 255, 255,  35};
    constexpr txui::Color TIME_PILL_BG  { 20,  22,  30, 220};
    constexpr txui::Color TIME_PILL_RIM {255, 255, 255,  22};
    constexpr txui::Color TXT_PRI       {245, 245, 250, 255};
    constexpr txui::Color ACCENT_BLUE   { 59, 130, 246, 255};
    constexpr txui::Color ACCENT_CYAN   { 56, 189, 248, 255};
}

AuraStatusCapsuleWidget::AuraStatusCapsuleWidget() = default;

txui::Size AuraStatusCapsuleWidget::measure_override(const txui::Constraints& constraints) noexcept {
    double w = constraints.max_width;
    if (w <= 0.0) w = 300.0;
    return txui::Size(w, 46.0);
}

void AuraStatusCapsuleWidget::layout_override(const txui::Rect&) noexcept {
}

void AuraStatusCapsuleWidget::paint_override(txui::Painter& painter) const noexcept {
    const auto& f = frame();
    const double cx = f.x() + f.width() * 0.5;

    // Center: Aura Status Capsule (warm frosted pill)
    constexpr double CAPSULE_H = 28.0;
    constexpr double CAPSULE_W = 274.0;
    painter.fill_rounded_rect(txui::Rect(cx - CAPSULE_W * 0.5, f.y() + 2.0, CAPSULE_W, CAPSULE_H), 14.0, CAPSULE_BG);
    painter.draw_rounded_rect(txui::Rect(cx - CAPSULE_W * 0.5, f.y() + 2.0, CAPSULE_W, CAPSULE_H), 14.0, 1.0, CAPSULE_RIM);

    // Live Clock & Date Assembly
    time_t raw_now = time(nullptr);
    struct tm tb;
    localtime_r(&raw_now, &tb);

    char ts[32];
    strftime(ts, sizeof(ts), "%I:%M %p", &tb);
    char* time_disp = (ts[0] == '0') ? ts + 1 : ts;

    // Time pill capsule on the Left: (cx - 96.0 to cx - 24.0, w=72.0)
    painter.fill_rounded_rect(txui::Rect(cx - 96.0, f.y() + 6.0, 72.0, 20.0), 10.0, TIME_PILL_BG);
    painter.fill_rounded_rect(txui::Rect(cx - 96.0, f.y() + 6.0, 72.0, 20.0), 10.0, TIME_PILL_RIM);
    double time_w = txui::FontMetrics::measure(time_disp, 12.0).width;
    double time_x = (cx - 96.0) + (72.0 - time_w) * 0.5;
    painter.draw_text(txui::Point(time_x, f.y() + 10.0), time_disp, TXT_PRI, 12.0, true);

    // Center Avatar Circle 'T' (Exact Center cx, y = 16.0)
    double cy = f.y() + 16.0;
    if (m_hover_center) {
        painter.draw_glow(txui::Point(cx, cy), 14.0, 22.0, txui::Color(56, 189, 248, 120));
        painter.fill_circle(txui::Point(cx, cy), 12.0, txui::Color(56, 189, 248, 255));
    } else {
        painter.draw_glow(txui::Point(cx, cy), 12.0, 20.0, txui::Color(59, 130, 246, 75));
        painter.fill_circle(txui::Point(cx, cy), 11.0, ACCENT_BLUE);
    }
    painter.draw_circle(txui::Point(cx, cy), 11.5, 1.0, txui::Color(147, 197, 253, 180));
    painter.draw_text(txui::Point(cx - 5.0, f.y() + 9.0), "T", txui::Color(255, 255, 255, 255), 13.0, true);

    // Date pill capsule on the Right: (cx + 24.0 to cx + 96.0, w=72.0)
    int cur_day = tb.tm_mday;
    const char* sfx = "th";
    if (cur_day % 10 == 1 && cur_day != 11) sfx = "st";
    else if (cur_day % 10 == 2 && cur_day != 12) sfx = "nd";
    else if (cur_day % 10 == 3 && cur_day != 13) sfx = "rd";
    char month_abbr[16];
    strftime(month_abbr, sizeof(month_abbr), "%b", &tb);
    char ds[32];
    snprintf(ds, sizeof(ds), "%s %d%s", month_abbr, cur_day, sfx);

    constexpr double DATE_PILL_W = 72.0;
    if (m_hover_date || m_calendar_open) {
        painter.fill_rounded_rect(txui::Rect(cx + 24.0, f.y() + 6.0, DATE_PILL_W, 20.0), 10.0, txui::Color(255, 255, 255, 30));
    } else {
        painter.fill_rounded_rect(txui::Rect(cx + 24.0, f.y() + 6.0, DATE_PILL_W, 20.0), 10.0, TIME_PILL_BG);
    }
    painter.fill_rounded_rect(txui::Rect(cx + 24.0, f.y() + 6.0, DATE_PILL_W, 20.0), 10.0, TIME_PILL_RIM);
    double date_w = txui::FontMetrics::measure(ds, 12.0).width;
    double date_x = (cx + 24.0) + (DATE_PILL_W - date_w) * 0.5;
    painter.draw_text(txui::Point(date_x, f.y() + 10.0), ds, (m_hover_date || m_calendar_open) ? ACCENT_CYAN : TXT_PRI, 12.0, true);
}

bool AuraStatusCapsuleWidget::handle_event(const txui::Event& event) noexcept {
    const auto& f = frame();
    const double cx = f.x() + f.width() * 0.5;

    if (event.type == txui::EventType::PointerMove) {
        double mx = event.pointer.x, my = event.pointer.y;
        bool h_cen = (std::hypot(mx - cx, my - (f.y() + 16.0)) <= 14.0);
        bool h_dat = (mx >= cx + 24.0 && mx <= cx + 96.0 && my >= f.y() + 4.0 && my <= f.y() + 28.0);

        if (m_hover_center != h_cen || m_hover_date != h_dat) {
            m_hover_center = h_cen;
            m_hover_date = h_dat;
            mark_needs_paint();
        }
        return h_cen || h_dat;
    }

    if (event.type == txui::EventType::PointerButtonPress) {
        if (event.pointer.button == txui::MouseButton::Left) {
            double mx = event.pointer.x, my = event.pointer.y;
            if (std::hypot(mx - cx, my - (f.y() + 16.0)) <= 14.0) {
                if (on_center_clicked) on_center_clicked();
                return true;
            }
            if (mx >= cx + 24.0 && mx <= cx + 96.0 && my >= f.y() + 4.0 && my <= f.y() + 28.0) {
                if (on_date_clicked) on_date_clicked();
                return true;
            }
        }
    }

    return false;
}

} // namespace tinexus::shell
