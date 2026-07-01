#include "plot_renderer.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iomanip>
#include <sstream>
#include <vector>

namespace viz {

namespace {

constexpr int kFont = cv::FONT_HERSHEY_SIMPLEX;
constexpr int kTickThickness = 1;
constexpr int kLabelThickness = 1;

const cv::Scalar kFigBg(240, 240, 240);
const cv::Scalar kAxesBg(255, 255, 255);
const cv::Scalar kAxesLine(0, 0, 0);
const cv::Scalar kGrid(200, 200, 200);
const cv::Scalar kLabel(30, 30, 30);
const cv::Scalar kTitle(0, 0, 0);
const cv::Scalar kMuted(120, 120, 120);

const cv::Scalar kMatlabBlue(189, 114, 0);
const cv::Scalar kMatlabOrange(41, 39, 214);
const cv::Scalar kMatlabGreen(47, 160, 44);
const cv::Scalar kStart(47, 160, 44);
const cv::Scalar kEnd(41, 39, 214);

struct PlotRect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int ylabel_right_x = 0;  // 竖排 Y 轴标题右边界
    int ytick_right_x = 0;   // Y 轴刻度数字右边界（与绘图区留空）
};

int verticalLabelWidth(const std::string& text, float scale) {
    if (text.empty()) return 0;
    int baseline = 0;
    const cv::Size sz = cv::getTextSize(text, kFont, scale, kLabelThickness, &baseline);
    return sz.height + baseline + 8;
}

struct TextStyle {
    float tick = 0.5f;
    float title = 0.55f;
    int tick_len = 5;
    int line_w = 2;
};

TextStyle styleFor(int w, int h) {
    TextStyle s;
    const float base = std::max(0.45f, std::min(0.95f, std::min(w, h) / 320.0f));
    s.tick = base * 0.88f;
    s.title = base * 1.05f;
    s.tick_len = std::max(4, h / 90);
    s.line_w = std::max(2, w / 450);
    return s;
}

std::string fmt(double v, int prec = 2) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

double niceStep(double range, int target_ticks) {
    if (range <= 0) return 1.0;
    const double raw = range / std::max(1, target_ticks);
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double norm = raw / mag;
    double nice;
    if (norm < 1.5) nice = 1.0;
    else if (norm < 3.0) nice = 2.0;
    else if (norm < 7.0) nice = 5.0;
    else nice = 10.0;
    return nice * mag;
}

int precForStep(double step) {
    if (step >= 10.0) return 0;
    if (step >= 1.0) return 1;
    if (step >= 0.1) return 2;
    return 3;
}

cv::Size textSize(const std::string& text, float scale, int thickness = kLabelThickness) {
    int baseline = 0;
    return cv::getTextSize(text, kFont, scale, thickness, &baseline);
}

void putTextClipped(cv::Mat& img, const std::string& text, cv::Point org,
                    float scale, const cv::Scalar& color, int thickness = kLabelThickness) {
    if (text.empty()) return;
    const cv::Size sz = textSize(text, scale, thickness);
    if (org.x < 0 || org.y - sz.height < 0 ||
        org.x + sz.width > img.cols || org.y + 4 > img.rows) {
        org.x = std::max(2, std::min(org.x, img.cols - sz.width - 2));
        org.y = std::max(sz.height + 2, std::min(org.y, img.rows - 4));
    }
    cv::putText(img, text, org, kFont, scale, color, thickness, cv::LINE_AA);
}

void centeredText(cv::Mat& img, const std::string& text, int cx, int baseline_y,
                  float scale, const cv::Scalar& color, int thickness = kLabelThickness) {
    const cv::Size sz = textSize(text, scale, thickness);
    putTextClipped(img, text, {cx - sz.width / 2, baseline_y}, scale, color, thickness);
}

void putVerticalText(cv::Mat& img, const std::string& text, int center_y, int right_x,
                     float scale, const cv::Scalar& color) {
    if (text.empty() || right_x <= 0) return;
    int baseline = 0;
    const cv::Size sz = cv::getTextSize(text, kFont, scale, kLabelThickness, &baseline);
    cv::Mat strip(sz.height + baseline + 8, sz.width + 8, CV_8UC3, kFigBg);
    cv::putText(strip, text, {4, sz.height + 4}, kFont, scale, color, kLabelThickness, cv::LINE_AA);
    cv::Mat rot;
    cv::rotate(strip, rot, cv::ROTATE_90_COUNTERCLOCKWISE);
    int x = std::max(2, right_x - rot.cols);
    int y = std::max(2, std::min(center_y - rot.rows / 2, img.rows - rot.rows - 2));
    if (x + rot.cols <= img.cols && y + rot.rows <= img.rows) {
        rot.copyTo(img(cv::Rect(x, y, rot.cols, rot.rows)));
    }
}

std::vector<std::string> buildTickLabels(double vmin, double vmax, double step, int prec) {
    std::vector<std::string> labels;
    if (step <= 0) return labels;
    for (double v = std::ceil(vmin / step) * step; v <= vmax + step * 0.001; v += step) {
        labels.push_back(fmt(v, prec));
    }
    return labels;
}

PlotRect measurePlotRect(int W, int H, float fs_tick, float fs_title,
                         const std::string& title, const std::string& xlabel,
                         const std::string& ylabel,
                         const std::vector<std::string>& x_tick_labels,
                         const std::vector<std::string>& y_tick_labels,
                         int tick_len) {
    int max_y_w = 0, max_x_h = 0;
    for (const auto& lab : y_tick_labels) {
        max_y_w = std::max(max_y_w, textSize(lab, fs_tick).width);
    }
    for (const auto& lab : x_tick_labels) {
        max_x_h = std::max(max_x_h, textSize(lab, fs_tick).height);
    }

    const int ylabel_w = verticalLabelWidth(ylabel, fs_tick);
    const int title_h = textSize(title, fs_title).height;
    const int xlabel_h = textSize(xlabel, fs_tick).height;

    constexpr int kGapYlabelTicks = 16;
    constexpr int kGapTicksAxis = 8;
    const int left = std::max(56, ylabel_w + kGapYlabelTicks + max_y_w + kGapTicksAxis + tick_len + 6);
    const int right = std::max(12, W / 40);
    const int top = std::max(24, title_h + 14);
    const int bottom = std::max(28, tick_len + max_x_h + xlabel_h + 16);

    PlotRect r;
    r.x0 = std::min(left, W - 80);
    r.y0 = std::min(top, H - 80);
    r.x1 = std::max(r.x0 + 40, W - right);
    r.y1 = std::max(r.y0 + 30, H - bottom);
    r.ylabel_right_x = ylabel_w + 4;
    r.ytick_right_x = r.x0 - tick_len - kGapTicksAxis;
    return r;
}

struct TimeRange {
    double t0 = 0, t_min = 0, t_max = 1;
};

TimeRange computeTimeRange(const std::vector<evt::MotionSample>& s,
                           const ChartViewConfig& view) {
    TimeRange r;
    if (s.empty()) return r;
    r.t0 = static_cast<double>(s.front().timestamp_us) * 1e-6;
    const double t_last = (static_cast<double>(s.back().timestamp_us) * 1e-6) - r.t0;
    if (view.use_time_window && view.time_window_sec > 0.0f) {
        r.t_max = t_last;
        r.t_min = std::max(0.0, t_last - static_cast<double>(view.time_window_sec));
    } else {
        r.t_min = 0.0;
        r.t_max = std::max(t_last, 1e-3);
    }
    return r;
}

std::vector<evt::MotionSample> filterByTimeWindow(
    const std::vector<evt::MotionSample>& s, const TimeRange& tr) {
    if (s.empty()) return {};
    std::vector<evt::MotionSample> out;
    for (const auto& m : s) {
        const double t = (static_cast<double>(m.timestamp_us) * 1e-6) - tr.t0;
        if (t >= tr.t_min - 1e-6 && t <= tr.t_max + 1e-6) out.push_back(m);
    }
    if (out.size() < 2 && s.size() >= 2) return s;
    return out;
}

std::string windowHint(const ChartViewConfig& view, const TimeRange& tr) {
    if (!view.use_time_window) return "full range";
    std::ostringstream oss;
    oss << fmt(tr.t_min, 1) << "s - " << fmt(tr.t_max, 1) << "s (win "
        << fmt(view.time_window_sec, 1) << "s)";
    return oss.str();
}

struct ValueRange { double v_min = 0, v_max = 1; };

ValueRange computeValueRange(const std::vector<evt::MotionSample>& s,
                             const TimeRange& tr,
                             const std::function<float(const evt::MotionSample&)>& getValue,
                             bool include_zero) {
    ValueRange vr;
    if (s.empty()) return vr;
    bool first = true;
    for (const auto& m : s) {
        const double t = (static_cast<double>(m.timestamp_us) * 1e-6) - tr.t0;
        if (t < tr.t_min || t > tr.t_max) continue;
        const float v = getValue(m);
        if (first) { vr.v_min = vr.v_max = v; first = false; }
        else {
            vr.v_min = std::min(vr.v_min, static_cast<double>(v));
            vr.v_max = std::max(vr.v_max, static_cast<double>(v));
        }
    }
    if (first) { vr.v_min = 0; vr.v_max = 1; }
    double range = vr.v_max - vr.v_min;
    if (range < 1e-4) { range = 1.0; vr.v_min -= 0.5; vr.v_max += 0.5; }
    const double pad = range * 0.08;
    vr.v_min -= pad;
    vr.v_max += pad;
    if (include_zero) {
        vr.v_min = std::min(vr.v_min, 0.0);
        vr.v_max = std::max(vr.v_max, 0.0);
    }
    return vr;
}

void drawMatlabTimeSeries(cv::Mat& img,
                          const std::vector<evt::MotionSample>& s,
                          const ChartViewConfig& view,
                          const std::function<float(const evt::MotionSample&)>& getValue,
                          const std::string& title,
                          const std::string& xlabel,
                          const std::string& ylabel,
                          const cv::Scalar& lineColor,
                          bool include_zero) {
    if (img.empty()) return;
    const int W = img.cols, H = img.rows;
    const TextStyle st = styleFor(W, H);
    img.setTo(kFigBg);

    if (s.size() < 2) {
        centeredText(img, "Waiting for data...", W / 2, H / 2, st.title, kMuted);
        return;
    }

    const TimeRange tr = computeTimeRange(s, view);
    const ValueRange vr = computeValueRange(s, tr, getValue, include_zero);
    const double tstep = niceStep(tr.t_max - tr.t_min, std::max(4, W / 120));
    const double vstep = niceStep(vr.v_max - vr.v_min, std::max(4, H / 100));
    const int tprec = precForStep(tstep);
    const int vprec = precForStep(vstep);

    const auto x_labels = buildTickLabels(tr.t_min, tr.t_max, tstep, tprec);
    const auto y_labels = buildTickLabels(vr.v_min, vr.v_max, vstep, vprec);
    const PlotRect plot = measurePlotRect(W, H, st.tick, st.title, title, xlabel, ylabel,
                                          x_labels, y_labels, st.tick_len);

    centeredText(img, title, W / 2, plot.y0 - 8, st.title, kTitle);
    const std::string hint = windowHint(view, tr);
    const cv::Size hint_sz = textSize(hint, st.tick * 0.85f);
    putTextClipped(img, hint, {W - hint_sz.width - 8, plot.y0 - 8},
                   st.tick * 0.85f, kMuted);

    auto map = [&](double t, float v) {
        const double nx = (t - tr.t_min) / (tr.t_max - tr.t_min);
        const double ny = (v - vr.v_min) / (vr.v_max - vr.v_min);
        return cv::Point(
            plot.x0 + static_cast<int>(nx * (plot.x1 - plot.x0)),
            plot.y1 - static_cast<int>(ny * (plot.y1 - plot.y0)));
    };

    cv::rectangle(img, {plot.x0, plot.y0}, {plot.x1, plot.y1}, kAxesBg, cv::FILLED);

    for (double t = std::ceil(tr.t_min / tstep) * tstep; t <= tr.t_max + 1e-9; t += tstep) {
        const int px = map(t, static_cast<float>(vr.v_min)).x;
        if (px > plot.x0 && px < plot.x1)
            cv::line(img, {px, plot.y0}, {px, plot.y1}, kGrid, 1, cv::LINE_AA);
    }
    for (double v = std::ceil(vr.v_min / vstep) * vstep; v <= vr.v_max + 1e-9; v += vstep) {
        const int py = map(tr.t_min, static_cast<float>(v)).y;
        if (py > plot.y0 && py < plot.y1)
            cv::line(img, {plot.x0, py}, {plot.x1, py}, kGrid, 1, cv::LINE_AA);
    }

    if (include_zero && vr.v_min < 0 && vr.v_max > 0) {
        const int y0 = map(tr.t_min, 0.0f).y;
        if (y0 >= plot.y0 && y0 <= plot.y1)
            cv::line(img, {plot.x0, y0}, {plot.x1, y0}, kAxesLine, 1, cv::LINE_AA);
    }

    for (size_t i = 1; i < s.size(); ++i) {
        const double ta = (static_cast<double>(s[i - 1].timestamp_us) * 1e-6) - tr.t0;
        const double tb = (static_cast<double>(s[i].timestamp_us) * 1e-6) - tr.t0;
        if (tb < tr.t_min || ta > tr.t_max) continue;
        cv::line(img, map(ta, getValue(s[i - 1])), map(tb, getValue(s[i])),
                 lineColor, st.line_w, cv::LINE_AA);
    }

    cv::rectangle(img, {plot.x0, plot.y0}, {plot.x1, plot.y1}, kAxesLine, 1, cv::LINE_AA);

    const int min_x_label_gap = std::max(28, textSize("00.0", st.tick).width + 6);
    int last_x_px = -100000;
    for (double t = std::ceil(tr.t_min / tstep) * tstep; t <= tr.t_max + 1e-9; t += tstep) {
        const int px = map(t, static_cast<float>(vr.v_min)).x;
        if (px < plot.x0 || px > plot.x1) continue;
        if (px - last_x_px < min_x_label_gap) continue;
        last_x_px = px;
        cv::line(img, {px, plot.y1}, {px, plot.y1 + st.tick_len}, kAxesLine, kTickThickness, cv::LINE_AA);
        const std::string lab = fmt(t, tprec);
        const cv::Size ts = textSize(lab, st.tick);
        centeredText(img, lab, px, plot.y1 + st.tick_len + ts.height + 4, st.tick, kLabel);
    }

    for (double v = std::ceil(vr.v_min / vstep) * vstep; v <= vr.v_max + 1e-9; v += vstep) {
        const int py = map(tr.t_min, static_cast<float>(v)).y;
        if (py < plot.y0 + 4 || py > plot.y1 - 4) continue;
        cv::line(img, {plot.x0 - st.tick_len, py}, {plot.x0, py}, kAxesLine, kTickThickness, cv::LINE_AA);
        const std::string lab = fmt(v, vprec);
        const cv::Size ts = textSize(lab, st.tick);
        putTextClipped(img, lab, {plot.ytick_right_x - ts.width, py + ts.height / 2},
                       st.tick, kLabel);
    }

    centeredText(img, xlabel, (plot.x0 + plot.x1) / 2, H - 6, st.tick, kLabel);
    putVerticalText(img, ylabel, (plot.y0 + plot.y1) / 2, plot.ylabel_right_x,
                    st.tick, kLabel);
}

} // namespace

PlotRenderer::PlotRenderer(std::string output_prefix)
    : prefix_(std::move(output_prefix)) {}

void PlotRenderer::drawTrajectory(cv::Mat& img,
                                  const std::vector<evt::MotionSample>& s,
                                  const evt::AnalyzerStatus& status,
                                  const ChartViewConfig& view) const {
    if (img.empty()) return;
    const int W = img.cols, H = img.rows;
    const TextStyle st = styleFor(W, H);
    img.setTo(kFigBg);

    if (s.size() < 2) {
        centeredText(img, "Waiting for data...", W / 2, H / 2, st.title, kMuted);
        traj_canvas_ = img.clone();
        return;
    }

    const TimeRange tr = computeTimeRange(s, view);
    const auto windowed = filterByTimeWindow(s, tr);
    const auto& pts = windowed.size() >= 2 ? windowed : s;

    float xmin = pts.front().x_um, xmax = pts.front().x_um;
    float ymin = pts.front().y_um, ymax = pts.front().y_um;
    for (const auto& p : pts) {
        xmin = std::min(xmin, p.x_um); xmax = std::max(xmax, p.x_um);
        ymin = std::min(ymin, p.y_um); ymax = std::max(ymax, p.y_um);
    }
    constexpr float kMinHalf = 15.0f;
    const float cx = 0.5f * (xmin + xmax), cy = 0.5f * (ymin + ymax);
    float half = std::max({0.5f * (xmax - xmin), 0.5f * (ymax - ymin), kMinHalf});
    xmin = cx - half; xmax = cx + half;
    ymin = cy - half; ymax = cy + half;

    const double xstep = niceStep(xmax - xmin, std::max(4, W / 120));
    const double ystep = niceStep(ymax - ymin, std::max(4, H / 100));
    const auto x_labels = buildTickLabels(xmin, xmax, xstep, precForStep(xstep));
    const auto y_labels = buildTickLabels(ymin, ymax, ystep, precForStep(ystep));

    const std::string title = "Displacement Trajectory";
    const PlotRect plot = measurePlotRect(W, H, st.tick, st.title, title, "X (um)", "Y (um)",
                                          x_labels, y_labels, st.tick_len);

    centeredText(img, title, W / 2, plot.y0 - 8, st.title, kTitle);
    std::ostringstream stxt;
    stxt << "ev=" << status.total_events << "  feat=" << status.n_features;
    putTextClipped(img, stxt.str(), {plot.x0 + 6, plot.y0 + textSize("A", st.tick).height + 4},
                   st.tick * 0.85f, kMuted);

    auto mapPt = [&](float x, float y) {
        return cv::Point(
            plot.x0 + static_cast<int>((x - xmin) / (xmax - xmin) * (plot.x1 - plot.x0)),
            plot.y1 - static_cast<int>((y - ymin) / (ymax - ymin) * (plot.y1 - plot.y0)));
    };

    cv::rectangle(img, {plot.x0, plot.y0}, {plot.x1, plot.y1}, kAxesBg, cv::FILLED);
    for (double xv = std::ceil(xmin / xstep) * xstep; xv <= xmax + 1e-6; xv += xstep) {
        const int px = mapPt(static_cast<float>(xv), ymin).x;
        if (px > plot.x0 && px < plot.x1)
            cv::line(img, {px, plot.y0}, {px, plot.y1}, kGrid, 1, cv::LINE_AA);
    }
    for (double yv = std::ceil(ymin / ystep) * ystep; yv <= ymax + 1e-6; yv += ystep) {
        const int py = mapPt(xmin, static_cast<float>(yv)).y;
        if (py > plot.y0 && py < plot.y1)
            cv::line(img, {plot.x0, py}, {plot.x1, py}, kGrid, 1, cv::LINE_AA);
    }

    for (size_t i = 1; i < pts.size(); ++i) {
        cv::line(img, mapPt(pts[i - 1].x_um, pts[i - 1].y_um),
                 mapPt(pts[i].x_um, pts[i].y_um), kMatlabBlue, st.line_w, cv::LINE_AA);
    }
    cv::circle(img, mapPt(pts.front().x_um, pts.front().y_um), 5, kStart, -1, cv::LINE_AA);
    cv::circle(img, mapPt(pts.back().x_um, pts.back().y_um), 5, kEnd, -1, cv::LINE_AA);
    cv::rectangle(img, {plot.x0, plot.y0}, {plot.x1, plot.y1}, kAxesLine, 1, cv::LINE_AA);

    const int min_x_gap = std::max(28, textSize("00.0", st.tick).width + 6);
    int last_px = -100000;
    for (double xv = std::ceil(xmin / xstep) * xstep; xv <= xmax + 1e-6; xv += xstep) {
        const int px = mapPt(static_cast<float>(xv), ymin).x;
        if (px < plot.x0 || px > plot.x1 || px - last_px < min_x_gap) continue;
        last_px = px;
        cv::line(img, {px, plot.y1}, {px, plot.y1 + st.tick_len}, kAxesLine, kTickThickness, cv::LINE_AA);
        const cv::Size ts = textSize(fmt(xv, precForStep(xstep)), st.tick);
        centeredText(img, fmt(xv, precForStep(xstep)), px, plot.y1 + st.tick_len + ts.height + 4,
                       st.tick, kLabel);
    }
    for (double yv = std::ceil(ymin / ystep) * ystep; yv <= ymax + 1e-6; yv += ystep) {
        const int py = mapPt(xmin, static_cast<float>(yv)).y;
        if (py < plot.y0 + 4 || py > plot.y1 - 4) continue;
        cv::line(img, {plot.x0 - st.tick_len, py}, {plot.x0, py}, kAxesLine, kTickThickness, cv::LINE_AA);
        const std::string lab = fmt(yv, precForStep(ystep));
        const cv::Size ts = textSize(lab, st.tick);
        putTextClipped(img, lab, {plot.ytick_right_x - ts.width, py + ts.height / 2},
                       st.tick, kLabel);
    }

    centeredText(img, "X (um)", (plot.x0 + plot.x1) / 2, H - 6, st.tick, kLabel);
    putVerticalText(img, "Y (um)", (plot.y0 + plot.y1) / 2, plot.ylabel_right_x,
                    st.tick, kLabel);

    const std::string hint = windowHint(view, tr);
    const cv::Size hint_sz = textSize(hint, st.tick * 0.85f);
    putTextClipped(img, hint, {plot.x1 - hint_sz.width, plot.y0 + 14}, st.tick * 0.85f, kMuted);

    traj_canvas_ = img.clone();
}

void PlotRenderer::drawSpeedVsTime(cv::Mat& img,
                                   const std::vector<evt::MotionSample>& s,
                                   const ChartViewConfig& view) const {
    drawMatlabTimeSeries(img, s, view,
                         [](const evt::MotionSample& m) { return m.speed_um_s; },
                         "Total speed |v| vs time", "Time (s)", "|v| (um/s)",
                         kMatlabBlue, false);
    speed_canvas_ = img.clone();
}

void PlotRenderer::drawVxVsTime(cv::Mat& img,
                                const std::vector<evt::MotionSample>& s,
                                const ChartViewConfig& view) const {
    drawMatlabTimeSeries(img, s, view,
                         [](const evt::MotionSample& m) { return m.vx_um_s; },
                         "v_x vs time", "Time (s)", "v_x (um/s)", kMatlabOrange, true);
    vx_canvas_ = img.clone();
}

void PlotRenderer::drawVyVsTime(cv::Mat& img,
                                const std::vector<evt::MotionSample>& s,
                                const ChartViewConfig& view) const {
    drawMatlabTimeSeries(img, s, view,
                         [](const evt::MotionSample& m) { return m.vy_um_s; },
                         "v_y vs time", "Time (s)", "v_y (um/s)", kMatlabGreen, true);
    vy_canvas_ = img.clone();
}

void PlotRenderer::saveFinalPlots() const {
    if (!traj_canvas_.empty()) cv::imwrite(prefix_ + "_trajectory.png", traj_canvas_);
    if (!speed_canvas_.empty()) cv::imwrite(prefix_ + "_speed_vs_time.png", speed_canvas_);
    if (!vx_canvas_.empty()) cv::imwrite(prefix_ + "_vx_vs_time.png", vx_canvas_);
    if (!vy_canvas_.empty()) cv::imwrite(prefix_ + "_vy_vs_time.png", vy_canvas_);
}

} // namespace viz
