#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"
#include <GLFW/glfw3.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
#include <algorithm>

// ── Layout ────────────────────────────────────────────────────────────────────
static constexpr float kTopH  = 44.0f;
static constexpr float kLeftW = 46.0f;
static constexpr float kRtW   = 218.0f;  // always-visible right watchlist panel
static constexpr float kST    = 4.0f;    // splitter thickness

// ── Instruments ───────────────────────────────────────────────────────────────
static const char* kTk[] = {
    "AAPL","TSLA","NVDA","MSFT","GOOGL","AMZN","META",
    "BTCUSDT","ETHUSDT","EURUSD","GBPUSD","XAUUSD","NKE","SPY"
};
static const char* kTF[] = { "1m","5m","15m","30m","1h","4h","1D","1W" };

// ── Drawing system ────────────────────────────────────────────────────────────
enum DrawType { DT_Trend=0, DT_HLine, DT_VLine, DT_Ray, DT_Rect };

struct DrawObj {
    DrawType t;
    int      slot;
    double   x1=0, y1=0, x2=0, y2=0;
    ImU32    col = IM_COL32(255, 200, 50, 220);
};

static std::vector<DrawObj> g_draw;

static DrawType ToolToDT(int tool) {
    switch (tool) {
        case 1: return DT_Trend;
        case 2: return DT_HLine;
        case 3: return DT_VLine;
        case 4: return DT_Ray;
        case 5: return DT_Rect;
        default: return DT_Trend;
    }
}

// ── App state ─────────────────────────────────────────────────────────────────
struct SlotCfg { int tk=0; int tf=5; };

struct App {
    int  mode   = 1;          // 1/2/4/6/8
    int  active = 0;          // active chart slot
    float sH    = 0.5f;       // horizontal split (for 2/4 modes)
    float sV    = 0.5f;       // vertical split (for 4+ modes)
    int  tool   = 0;          // 0=cursor, 1-8=draw tools
    int  wlIdx  = 0;          // active watchlist tab

    SlotCfg slots[8];

    // In-progress drawing
    bool   drawing  = false;
    int    drawSlot = -1;
    double dx1=0, dy1=0, dx2=0, dy2=0;
} g_s;

// ── OHLC data ─────────────────────────────────────────────────────────────────
struct Bar { double t, o, h, l, c; };
static std::vector<Bar> g_bars;
static double g_ymin = 80.0, g_ymax = 220.0;

// Pre-computed MA20 and anchor arrays (filled once)
static std::vector<double> g_anch_x, g_anch_y;
static std::vector<double> g_ma_x,   g_ma_y;

// ── Watchlist data ────────────────────────────────────────────────────────────
struct WItem  { const char* sym; float pr; float ch; };
struct WGroup { const char* nm; bool open=true; std::vector<WItem> items; };
struct WList  { const char* nm; std::vector<WGroup> groups; };
static std::vector<WList> g_wls;

// ── Data generation ───────────────────────────────────────────────────────────
static void GenBars() {
    const int N = 200;
    g_bars.resize(N);
    srand(42);
    for (int i = 0; i < N; i++) {
        double wave = std::sin(i*0.08)*15.0 + std::sin(i*0.025)*30.0;
        double noise = ((rand()%200)-100)*0.05;
        double mid   = 150.0 + wave + noise;
        double body  = 0.5 + (rand()%100)*0.03;
        g_bars[i].t  = (double)i;
        g_bars[i].o  = mid - body*0.5;
        g_bars[i].c  = mid + body*0.5;
        g_bars[i].h  = std::max(g_bars[i].o, g_bars[i].c) + (rand()%60)*0.04;
        g_bars[i].l  = std::min(g_bars[i].o, g_bars[i].c) - (rand()%60)*0.04;
    }
    // Bounds
    g_ymin = 1e9; g_ymax = -1e9;
    for (const auto& b : g_bars) { g_ymin=std::min(g_ymin,b.l); g_ymax=std::max(g_ymax,b.h); }
    double pad = (g_ymax-g_ymin)*0.06;
    g_ymin -= pad; g_ymax += pad;

    // Anchor line (full X span, transparent)
    g_anch_x.resize(N); g_anch_y.resize(N);
    for (int i = 0; i < N; i++) { g_anch_x[i]=g_bars[i].t; g_anch_y[i]=g_bars[i].c; }

    // MA20
    for (int i = 19; i < N; i++) {
        double s=0; for (int j=0;j<20;j++) s+=g_bars[i-j].c;
        g_ma_x.push_back(g_bars[i].t);
        g_ma_y.push_back(s/20.0);
    }
}

static void GenWatchlists() {
    g_wls = {
        { "Stocks", {
            { "Tech", true, {
                {"AAPL", 213.32f, 1.24f}, {"MSFT", 415.80f, 0.89f},
                {"GOOGL",180.44f, 2.31f}, {"NVDA", 875.60f, 3.14f},
                {"META", 505.10f,-0.42f}, {"AMZN", 196.20f, 0.67f},
                {"NKE",   94.50f,-1.10f},
            }},
            { "Financials", true, {
                {"JPM", 200.15f, 0.55f}, {"GS",  453.20f,-1.20f},
                {"V",   275.00f, 0.31f},
            }},
        }},
        { "Crypto", {
            { "Large Cap", true, {
                {"BTC",  68450.0f,  2.10f}, {"ETH",  3820.0f,  1.45f},
                {"SOL",   183.0f,   3.80f}, {"BNB",   610.0f,  0.90f},
            }},
            { "Alts", false, {
                {"DOGE", 0.18f,  5.20f}, {"ADA", 0.58f, -1.10f},
                {"DOT",  9.20f,  2.40f},
            }},
        }},
        { "Forex", {
            { "Majors", true, {
                {"EURUSD",1.0854f, 0.12f}, {"GBPUSD",1.2710f,-0.08f},
                {"USDJPY",154.32f,-0.30f}, {"AUDUSD",0.6520f, 0.15f},
            }},
        }},
    };
}

// ── Drawing tool icons ────────────────────────────────────────────────────────
static void DrawToolIcon(ImDrawList* dl, ImVec2 c, int tool, bool act) {
    ImU32 col  = act ? IM_COL32(185,215,255,255) : IM_COL32(120,128,145,210);
    ImU32 col2 = act ? IM_COL32(145,175,235,200) : IM_COL32( 90, 96,112,160);
    float r = 8.5f;

    switch (tool) {
        case 0: { // Cursor / arrow
            ImVec2 tip(c.x-r*0.2f, c.y-r);
            ImVec2 br (c.x+r*0.5f, c.y+r*0.6f);
            ImVec2 ml (c.x-r*0.2f, c.y+r*0.15f);
            dl->AddLine(tip, br, col, 1.5f);
            dl->AddLine(tip, ImVec2(c.x-r*0.9f, c.y+r*0.8f), col, 1.5f);
            dl->AddLine(ml,  br, col, 1.5f);
            break;
        }
        case 1: { // Trend line
            ImVec2 a(c.x-r, c.y+r*0.55f), b(c.x+r, c.y-r*0.55f);
            dl->AddLine(a, b, col, 1.5f);
            dl->AddCircleFilled(a, 2.8f, col);
            dl->AddCircleFilled(b, 2.8f, col);
            break;
        }
        case 2: { // Horizontal line (H-line)
            dl->AddLine(ImVec2(c.x-r, c.y), ImVec2(c.x+r, c.y), col, 1.8f);
            dl->AddCircleFilled(ImVec2(c.x-r, c.y), 2.2f, col);
            // Right arrowhead
            dl->AddTriangleFilled(
                ImVec2(c.x+r, c.y),
                ImVec2(c.x+r-5, c.y-3),
                ImVec2(c.x+r-5, c.y+3), col);
            // Small tick marks above/below
            dl->AddLine(ImVec2(c.x-2, c.y-4), ImVec2(c.x-2, c.y+4), col2, 1.0f);
            dl->AddLine(ImVec2(c.x+2, c.y-4), ImVec2(c.x+2, c.y+4), col2, 1.0f);
            break;
        }
        case 3: { // Vertical line
            dl->AddLine(ImVec2(c.x, c.y-r), ImVec2(c.x, c.y+r), col, 1.8f);
            dl->AddCircleFilled(ImVec2(c.x, c.y-r), 2.2f, col);
            // Bottom arrowhead
            dl->AddTriangleFilled(
                ImVec2(c.x, c.y+r),
                ImVec2(c.x-3, c.y+r-5),
                ImVec2(c.x+3, c.y+r-5), col);
            break;
        }
        case 4: { // Ray
            ImVec2 a(c.x-r, c.y+r*0.4f), b(c.x+r, c.y-r*0.4f);
            dl->AddLine(a, b, col, 1.5f);
            dl->AddCircleFilled(a, 2.5f, col);
            // Arrow tip
            float ang = std::atan2(a.y-b.y, a.x-b.x);
            dl->AddTriangleFilled(b,
                ImVec2(b.x+std::cos(ang+0.5f)*6, b.y+std::sin(ang+0.5f)*6),
                ImVec2(b.x+std::cos(ang-0.5f)*6, b.y+std::sin(ang-0.5f)*6),
                col);
            break;
        }
        case 5: { // Rectangle
            float hw=r*0.95f, hh=r*0.6f;
            dl->AddRect(ImVec2(c.x-hw,c.y-hh), ImVec2(c.x+hw,c.y+hh), col, 1.5f, 0, 1.5f);
            // Corner dots
            dl->AddCircleFilled(ImVec2(c.x-hw, c.y-hh), 2.0f, col);
            dl->AddCircleFilled(ImVec2(c.x+hw, c.y+hh), 2.0f, col);
            break;
        }
        case 6: { // Fibonacci (horizontal lines at fib levels)
            float levels[] = {-r*0.75f, -r*0.25f, r*0.10f, r*0.45f, r*0.75f};
            for (int i = 0; i < 5; i++) {
                float alpha = 255 - i*35;
                ImU32 lc = (col & 0x00FFFFFF) | ((int)alpha << 24);
                dl->AddLine(ImVec2(c.x-r, c.y+levels[i]), ImVec2(c.x+r, c.y+levels[i]), lc, 1.0f);
            }
            break;
        }
        case 7: { // Text "T"
            dl->AddLine(ImVec2(c.x-r*0.75f,c.y-r*0.6f),
                       ImVec2(c.x+r*0.75f,c.y-r*0.6f), col, 2.0f);
            dl->AddLine(ImVec2(c.x,c.y-r*0.6f),
                       ImVec2(c.x,c.y+r*0.65f), col, 1.8f);
            break;
        }
        case 8: { // Crosshair / eraser
            dl->AddLine(ImVec2(c.x-r,c.y),  ImVec2(c.x+r,c.y),  col, 1.2f);
            dl->AddLine(ImVec2(c.x,c.y-r),  ImVec2(c.x,c.y+r),  col, 1.2f);
            dl->AddCircle(c, r*0.35f, col, 16, 1.2f);
            break;
        }
    }
}

// ── Candlestick chart + drawing ───────────────────────────────────────────────
static void DrawCandleChart(const char* id, ImVec2 size, int slot) {
    const int N = (int)g_bars.size();
    if (N == 0) return;

    ImPlot::SetNextAxesLimits(0.0, (double)N, g_ymin, g_ymax, ImPlotCond_Once);

    // Disable ImPlot pan/zoom when a drawing tool is active
    ImPlotFlags pf = ImPlotFlags_NoLegend | ImPlotFlags_NoTitle | ImPlotFlags_NoMenus;
    if (g_s.tool != 0) pf |= ImPlotFlags_NoInputs;

    if (!ImPlot::BeginPlot(id, size, pf)) return;

    ImPlot::SetupAxes(nullptr, nullptr,
        ImPlotAxisFlags_NoTickLabels,
        ImPlotAxisFlags_Opposite);

    ImDrawList* dl = ImPlot::GetPlotDrawList();
    ImPlot::PushPlotClipRect();

    // Bar half-width in pixels
    ImVec2 px0 = ImPlot::PlotToPixels(0.0, 0.0);
    ImVec2 px1 = ImPlot::PlotToPixels(1.0, 0.0);
    float hw = std::max(1.0f, (px1.x - px0.x) * 0.38f);

    // Candles
    for (const auto& b : g_bars) {
        bool  bull = b.c >= b.o;
        ImU32 col  = bull ? IM_COL32(38,166,154,255) : IM_COL32(239,83,80,255);
        ImVec2 op=ImPlot::PlotToPixels(b.t,b.o), cp=ImPlot::PlotToPixels(b.t,b.c);
        ImVec2 hp=ImPlot::PlotToPixels(b.t,b.h), lp=ImPlot::PlotToPixels(b.t,b.l);
        dl->AddLine(hp, lp, col, 1.0f);
        float y0=std::min(op.y,cp.y), y1=std::max(op.y,cp.y);
        if (y1-y0 < 1.0f) y1=y0+1.0f;
        dl->AddRectFilled(ImVec2(op.x-hw,y0), ImVec2(op.x+hw,y1), col);
    }

    // Existing drawing objects for this slot
    ImPlotRect lim = ImPlot::GetPlotLimits();
    for (const auto& d : g_draw) {
        if (d.slot != slot) continue;
        switch (d.t) {
            case DT_Trend: {
                auto a=ImPlot::PlotToPixels(d.x1,d.y1), b=ImPlot::PlotToPixels(d.x2,d.y2);
                dl->AddLine(a, b, d.col, 1.8f);
                dl->AddCircleFilled(a, 3.5f, d.col);
                dl->AddCircleFilled(b, 3.5f, d.col);
                break;
            }
            case DT_HLine: {
                auto a=ImPlot::PlotToPixels(lim.X.Min,d.y1), b=ImPlot::PlotToPixels(lim.X.Max,d.y1);
                dl->AddLine(a, b, d.col, 1.2f);
                // Label on right
                char buf[16]; snprintf(buf,sizeof(buf),"%.2f",(float)d.y1);
                ImVec2 tp(b.x-4, b.y-9);
                dl->AddText(tp, d.col, buf);
                break;
            }
            case DT_VLine: {
                auto a=ImPlot::PlotToPixels(d.x1,lim.Y.Min), b=ImPlot::PlotToPixels(d.x1,lim.Y.Max);
                dl->AddLine(a, b, d.col, 1.2f);
                break;
            }
            case DT_Ray: {
                if (std::abs(d.x2-d.x1) > 0.01) {
                    double slope = (d.y2-d.y1)/(d.x2-d.x1);
                    double xe = lim.X.Max;
                    double ye = d.y1 + slope*(xe-d.x1);
                    auto a=ImPlot::PlotToPixels(d.x1,d.y1), b=ImPlot::PlotToPixels(xe,ye);
                    dl->AddLine(a, b, d.col, 1.8f);
                    dl->AddCircleFilled(a, 3.5f, d.col);
                }
                break;
            }
            case DT_Rect: {
                auto a=ImPlot::PlotToPixels(d.x1,d.y1), b=ImPlot::PlotToPixels(d.x2,d.y2);
                float rx0=std::min(a.x,b.x), ry0=std::min(a.y,b.y);
                float rx1=std::max(a.x,b.x), ry1=std::max(a.y,b.y);
                dl->AddRectFilled(ImVec2(rx0,ry0),ImVec2(rx1,ry1), IM_COL32(255,200,50,18));
                dl->AddRect(ImVec2(rx0,ry0),ImVec2(rx1,ry1), d.col, 0, 0, 1.5f);
                break;
            }
        }
    }

    // In-progress drawing preview
    if (g_s.drawing && g_s.drawSlot == slot && g_s.tool > 0 && g_s.tool < 6) {
        ImU32 prev = IM_COL32(255,200,50,160);
        switch (ToolToDT(g_s.tool)) {
            case DT_Trend: {
                auto a=ImPlot::PlotToPixels(g_s.dx1,g_s.dy1), b=ImPlot::PlotToPixels(g_s.dx2,g_s.dy2);
                dl->AddLine(a, b, prev, 1.5f);
                dl->AddCircleFilled(a, 3.0f, prev);
                break;
            }
            case DT_HLine: {
                auto a=ImPlot::PlotToPixels(lim.X.Min,g_s.dy1), b=ImPlot::PlotToPixels(lim.X.Max,g_s.dy1);
                dl->AddLine(a, b, prev, 1.2f);
                break;
            }
            case DT_VLine: {
                auto a=ImPlot::PlotToPixels(g_s.dx1,lim.Y.Min), b=ImPlot::PlotToPixels(g_s.dx1,lim.Y.Max);
                dl->AddLine(a, b, prev, 1.2f);
                break;
            }
            case DT_Ray: {
                if (std::abs(g_s.dx2-g_s.dx1) > 0.01) {
                    double slope=(g_s.dy2-g_s.dy1)/(g_s.dx2-g_s.dx1);
                    double xe=lim.X.Max, ye=g_s.dy1+slope*(xe-g_s.dx1);
                    auto a=ImPlot::PlotToPixels(g_s.dx1,g_s.dy1), b=ImPlot::PlotToPixels(xe,ye);
                    dl->AddLine(a, b, prev, 1.5f);
                    dl->AddCircleFilled(a, 3.0f, prev);
                }
                break;
            }
            case DT_Rect: {
                auto a=ImPlot::PlotToPixels(g_s.dx1,g_s.dy1), b=ImPlot::PlotToPixels(g_s.dx2,g_s.dy2);
                float rx0=std::min(a.x,b.x), ry0=std::min(a.y,b.y);
                float rx1=std::max(a.x,b.x), ry1=std::max(a.y,b.y);
                dl->AddRectFilled(ImVec2(rx0,ry0),ImVec2(rx1,ry1), IM_COL32(255,200,50,18));
                dl->AddRect(ImVec2(rx0,ry0),ImVec2(rx1,ry1), prev, 0, 0, 1.5f);
                break;
            }
        }
    }

    ImPlot::PopPlotClipRect();

    // ── Drawing interaction ───────────────────────────────────────────────────
    // Use PixelsToPlot so we work correctly regardless of ImPlot hover state.
    // Hover is detected via the child window, not ImPlot internals.
    bool plotHov = ImPlot::IsPlotHovered();

    if (g_s.tool != 0) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

        if (plotHov) {
            ImPlotPoint mp = ImPlot::GetPlotMousePos();
            bool needClick = (g_s.tool == 2 || g_s.tool == 3);

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !g_s.drawing) {
                g_s.drawing  = true;
                g_s.drawSlot = slot;
                g_s.dx1 = g_s.dx2 = mp.x;
                g_s.dy1 = g_s.dy2 = mp.y;

                if (needClick) {
                    DrawObj obj; obj.t=ToolToDT(g_s.tool); obj.slot=slot;
                    obj.x1=mp.x; obj.y1=mp.y; obj.x2=mp.x; obj.y2=mp.y;
                    g_draw.push_back(obj);
                    g_s.drawing = false;
                }
            }

            // Update second point while dragging (even between frames)
            if (g_s.drawing && g_s.drawSlot == slot && !needClick) {
                g_s.dx2 = mp.x;
                g_s.dy2 = mp.y;
            }
        }

        // Finalize on mouse release (works even if mouse left plot area)
        if (g_s.drawing && g_s.drawSlot == slot && g_s.tool > 0 && g_s.tool < 6) {
            bool needClick = (g_s.tool == 2 || g_s.tool == 3);
            if (!needClick && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                if (std::abs(g_s.dx2-g_s.dx1) > 0.3 || std::abs(g_s.dy2-g_s.dy1) > 0.3) {
                    DrawObj obj; obj.t=ToolToDT(g_s.tool); obj.slot=slot;
                    obj.x1=g_s.dx1; obj.y1=g_s.dy1; obj.x2=g_s.dx2; obj.y2=g_s.dy2;
                    g_draw.push_back(obj);
                }
                g_s.drawing = false;
            }
        }
    }

    // Transparent anchor (full range) + MA20
    {
        ImPlotSpec anch; anch.LineColor=ImVec4(0,0,0,0); anch.Flags=ImPlotItemFlags_NoLegend;
        ImPlot::PlotLine("##anch", g_anch_x.data(), g_anch_y.data(), N, anch);

        ImPlotSpec ma; ma.LineColor=ImVec4(0.92f,0.78f,0.22f,0.85f); ma.LineWeight=1.2f;
        ImPlot::PlotLine("##ma", g_ma_x.data(), g_ma_y.data(), (int)g_ma_x.size(), ma);
    }

    ImPlot::EndPlot();
}

// ── Chart slot ────────────────────────────────────────────────────────────────
static void RenderChartSlot(int idx, ImVec2 pos, ImVec2 sz) {
    if (sz.x < 8 || sz.y < 8) return;
    bool act = (g_s.active == idx);

    ImGui::SetCursorPos(pos);
    ImGui::PushStyleColor(ImGuiCol_Border,
        act ? ImVec4(0.31f,0.51f,0.90f,1.0f) : ImVec4(0.17f,0.17f,0.19f,1.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.09f,0.09f,0.11f,1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, act ? 2.0f : 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5,3));

    char cid[32]; snprintf(cid,sizeof(cid),"##sl%d",idx);
    if (ImGui::BeginChild(cid, sz, true,
            ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) {

        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(0))
            g_s.active = idx;

        // Slot header
        SlotCfg& sc = g_s.slots[idx];
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f,0.88f,0.95f,1.0f));
        ImGui::Text("%s", kTk[sc.tk]);
        ImGui::PopStyleColor();
        ImGui::SameLine(0,6);
        ImGui::TextDisabled("%s", kTF[sc.tf]);

        char pid[32]; snprintf(pid,sizeof(pid),"##cv%d",idx);
        DrawCandleChart(pid, ImGui::GetContentRegionAvail(), idx);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

// ── Splitters ─────────────────────────────────────────────────────────────────
static void VSplit(ImVec2 pos, float h, float& r, float W) {
    ImGui::SetCursorPos(pos);
    ImGui::InvisibleButton("##vs", ImVec2(kST, h));
    if (ImGui::IsItemHovered()||ImGui::IsItemActive())
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive()) {
        float nv = r + ImGui::GetIO().MouseDelta.x/W;
        r = nv<0.1f?0.1f:nv>0.9f?0.9f:nv;
    }
    ImVec2 mn=ImGui::GetItemRectMin(),mx=ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled(mn,mx, IM_COL32(38,38,42,255));
}

static void HSplit(ImVec2 pos, float w, float& r, float H) {
    ImGui::SetCursorPos(pos);
    ImGui::InvisibleButton("##hs", ImVec2(w, kST));
    if (ImGui::IsItemHovered()||ImGui::IsItemActive())
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (ImGui::IsItemActive()) {
        float nv = r + ImGui::GetIO().MouseDelta.y/H;
        r = nv<0.1f?0.1f:nv>0.9f?0.9f:nv;
    }
    ImVec2 mn=ImGui::GetItemRectMin(),mx=ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled(mn,mx, IM_COL32(38,38,42,255));
}

// ── Chart area ────────────────────────────────────────────────────────────────
static void RenderChartArea(float x, float y, float w, float h) {
    if (w<20||h<20) return;
    ImGui::SetNextWindowPos(ImVec2(x,y));
    ImGui::SetNextWindowSize(ImVec2(w,h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0,0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f,0.07f,0.09f,1));

    ImGuiWindowFlags f = ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|
                         ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
                         ImGuiWindowFlags_NoBringToFrontOnFocus|
                         ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("##ca", nullptr, f);

    int m = g_s.mode;

    if (m == 1) {
        RenderChartSlot(0, ImVec2(0,0), ImVec2(w,h));

    } else if (m == 2) {
        float lw=std::max(60.f,w*g_s.sH-kST/2), rw=std::max(60.f,w-lw-kST);
        RenderChartSlot(0, ImVec2(0,0),       ImVec2(lw,h));
        VSplit(          ImVec2(lw,0),         h, g_s.sH, w);
        RenderChartSlot(1, ImVec2(lw+kST,0),  ImVec2(rw,h));

    } else if (m == 4) {
        float lw=std::max(60.f,w*g_s.sH-kST/2), rw=std::max(60.f,w-lw-kST);
        float th=std::max(50.f,h*g_s.sV-kST/2), bh=std::max(50.f,h-th-kST);
        RenderChartSlot(0, ImVec2(0,0),           ImVec2(lw,th));
        RenderChartSlot(1, ImVec2(lw+kST,0),      ImVec2(rw,th));
        RenderChartSlot(2, ImVec2(0,th+kST),      ImVec2(lw,bh));
        RenderChartSlot(3, ImVec2(lw+kST,th+kST), ImVec2(rw,bh));
        VSplit(ImVec2(lw,0),  h, g_s.sH, w);
        HSplit(ImVec2(0,th),  w, g_s.sV, h);

    } else { // 6 or 8 charts — equal column widths
        int cols = (m == 6) ? 3 : 4;
        float cw = (w - kST*(cols-1)) / cols;
        float th = std::max(50.f, h*g_s.sV-kST/2);
        float bh = std::max(50.f, h-th-kST);

        for (int r = 0; r < 2; r++) {
            float ry = (r==0) ? 0 : th+kST;
            float rh = (r==0) ? th : bh;
            for (int c = 0; c < cols; c++) {
                int idx = r*cols + c;
                float cx = c*(cw+kST);
                RenderChartSlot(idx, ImVec2(cx,ry), ImVec2(cw,rh));
            }
        }
        // Column dividers (visual only)
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        for (int c = 1; c < cols; c++) {
            float sx = wp.x + c*(cw+kST) - kST;
            dl->AddRectFilled(ImVec2(sx,wp.y), ImVec2(sx+kST,wp.y+h), IM_COL32(38,38,42,255));
        }
        // Horizontal splitter (draggable)
        HSplit(ImVec2(0,th), w, g_s.sV, h);
    }

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

// ── Top bar ───────────────────────────────────────────────────────────────────
static void RenderTopBar(float winW) {
    ImGui::SetNextWindowPos(ImVec2(0,0));
    ImGui::SetNextWindowSize(ImVec2(winW, kTopH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10,7));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(4,0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,    3);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.11f,0.11f,0.13f,1));

    ImGuiWindowFlags wf = ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|
                          ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
                          ImGuiWindowFlags_NoBringToFrontOnFocus|ImGuiWindowFlags_NoScrollbar;
    ImGui::Begin("##top", nullptr, wf);

    float bh = 29.0f;
    SlotCfg& sc = g_s.slots[g_s.active];

    // ── Ticker ──
    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.17f,0.27f,0.50f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f,0.33f,0.60f,1));
    if (ImGui::Button(kTk[sc.tk], ImVec2(88,bh))) ImGui::OpenPopup("##tp");
    ImGui::PopStyleColor(2);

    if (ImGui::BeginPopup("##tp")) {
        ImGui::TextDisabled("Select ticker");
        ImGui::Separator();
        for (int i=0;i<(int)IM_ARRAYSIZE(kTk);i++)
            if (ImGui::Selectable(kTk[i], sc.tk==i, 0, ImVec2(110,0))) sc.tk=i;
        ImGui::EndPopup();
    }

    ImGui::SameLine(0,10); ImGui::TextDisabled("|"); ImGui::SameLine(0,10);

    // ── Timeframes ──
    for (int i=0;i<(int)IM_ARRAYSIZE(kTF);i++) {
        if (i>0) ImGui::SameLine(0,2);
        bool a=(sc.tf==i);
        ImGui::PushStyleColor(ImGuiCol_Button,
            a?ImVec4(0.19f,0.33f,0.62f,1):ImVec4(0.15f,0.15f,0.17f,1));
        ImGui::PushStyleColor(ImGuiCol_Text,
            a?ImVec4(1,1,1,1):ImVec4(0.58f,0.58f,0.60f,1));
        if (ImGui::Button(kTF[i], ImVec2(33,bh))) sc.tf=i;
        ImGui::PopStyleColor(2);
    }

    ImGui::SameLine(0,10); ImGui::TextDisabled("|"); ImGui::SameLine(0,10);

    // ── Chart mode dropdown ──
    static const char* modeLabels[]={" 1 Chart ","2 Charts ","4 Charts ","6 Charts ","8 Charts "};
    static const int   modeVals[] = {1, 2, 4, 6, 8};
    int curIdx=0;
    for (int i=0;i<5;i++) if (g_s.mode==modeVals[i]) { curIdx=i; break; }

    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.15f,0.15f,0.17f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.19f,0.19f,0.22f,1));
    char modeBtn[32]; snprintf(modeBtn,sizeof(modeBtn),"%s v",modeLabels[curIdx]);
    if (ImGui::Button(modeBtn, ImVec2(92,bh))) ImGui::OpenPopup("##mp");
    ImGui::PopStyleColor(2);

    if (ImGui::BeginPopup("##mp")) {
        ImGui::TextDisabled("Chart layout");
        ImGui::Separator();
        for (int i=0;i<5;i++) {
            if (ImGui::Selectable(modeLabels[i], g_s.mode==modeVals[i], 0, ImVec2(100,0))) {
                g_s.mode   = modeVals[i];
                g_s.active = 0;
                // Assign different tickers to new slots
                for (int s=0;s<8;s++) g_s.slots[s].tk = s % (int)IM_ARRAYSIZE(kTk);
            }
        }
        ImGui::EndPopup();
    }

    ImGui::SameLine(0,10); ImGui::TextDisabled("|"); ImGui::SameLine(0,10);

    // ── Indicators ──
    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.15f,0.15f,0.17f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.19f,0.19f,0.22f,1));
    ImGui::PushStyleColor(ImGuiCol_Text,          ImVec4(0.58f,0.58f,0.60f,1));
    ImGui::Button("+ Indicators", ImVec2(100,bh));
    ImGui::PopStyleColor(3);

    // ── Right status hint ──
    if (g_s.tool != 0 && g_s.tool < 6) {
        static const char* hints[]={"","Draw: click+drag to place trend line",
            "Draw: click to place H-line","Draw: click to place V-line",
            "Draw: click+drag to place ray","Draw: click+drag to place rectangle"};
        ImGui::SameLine(0,16);
        ImGui::TextColored(ImVec4(0.85f,0.75f,0.30f,0.9f), "%s", hints[g_s.tool]);
        ImGui::SameLine(0,12);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f,0.20f,0.20f,1));
        if (ImGui::SmallButton("ESC")) { g_s.tool=0; g_s.drawing=false; }
        ImGui::PopStyleColor();
    }

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(5);
}

// ── Left panel: drawing tools ─────────────────────────────────────────────────
static void RenderLeftPanel(float winH) {
    ImGui::SetNextWindowPos(ImVec2(0,kTopH));
    ImGui::SetNextWindowSize(ImVec2(kLeftW, winH-kTopH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(5,10));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(0,3));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,    4);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f,0.10f,0.12f,1));

    ImGuiWindowFlags wf = ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|
                          ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
                          ImGuiWindowFlags_NoBringToFrontOnFocus|ImGuiWindowFlags_NoScrollbar;
    ImGui::Begin("##lp", nullptr, wf);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float sz = 36.0f;
    const int   N  = 9;

    // Tooltips for tools
    static const char* tooltips[] = {
        "Cursor",
        "Trend Line",
        "Horizontal Line",
        "Vertical Line",
        "Ray",
        "Rectangle",
        "Fibonacci",
        "Text",
        "Crosshair"
    };

    for (int i=0;i<N;i++) {
        if (i==1) { ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); }

        bool act = (g_s.tool == i);
        ImGui::PushStyleColor(ImGuiCol_Button,
            act ? ImVec4(0.19f,0.32f,0.57f,1) : ImVec4(0.12f,0.12f,0.14f,0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f,0.18f,0.22f,1));

        char id[16]; snprintf(id,sizeof(id),"##lt%d",i);
        if (ImGui::Button(id, ImVec2(sz,sz))) {
            g_s.tool    = (g_s.tool==i && i==0) ? 0 : i;
            g_s.drawing = false;
        }

        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tooltips[i]);

        // Draw icon centered on button
        ImVec2 mn=ImGui::GetItemRectMin(), mx=ImGui::GetItemRectMax();
        ImVec2 c((mn.x+mx.x)*0.5f, (mn.y+mx.y)*0.5f);
        DrawToolIcon(dl, c, i, act);

        ImGui::PopStyleColor(2);
    }

    // Clear all drawings button
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.12f,0.12f,0.14f,0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.40f,0.18f,0.18f,1));
    if (ImGui::Button("##clr", ImVec2(sz,sz))) g_draw.clear();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear all drawings");
    {   // X icon
        ImVec2 mn=ImGui::GetItemRectMin(), mx=ImGui::GetItemRectMax();
        ImVec2 c((mn.x+mx.x)*0.5f,(mn.y+mx.y)*0.5f);
        ImU32 xc=IM_COL32(160,80,80,200);
        dl->AddLine(ImVec2(c.x-7,c.y-7),ImVec2(c.x+7,c.y+7),xc,1.8f);
        dl->AddLine(ImVec2(c.x+7,c.y-7),ImVec2(c.x-7,c.y+7),xc,1.8f);
    }
    ImGui::PopStyleColor(2);

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(5);
}

// ── Right panel: always-visible watchlist ─────────────────────────────────────
static void RenderRightPanel(float winH, float winW) {
    float px = winW - kRtW;
    ImGui::SetNextWindowPos(ImVec2(px, kTopH));
    ImGui::SetNextWindowSize(ImVec2(kRtW, winH-kTopH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(8,8));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.11f,0.11f,0.13f,1));

    ImGuiWindowFlags wf = ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|
                          ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
                          ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##rp", nullptr, wf);

    // Watchlist tabs
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8,4));
    ImGui::PushStyleColor(ImGuiCol_TabSelected,    ImVec4(0.17f,0.27f,0.48f,1));
    ImGui::PushStyleColor(ImGuiCol_TabHovered,     ImVec4(0.18f,0.18f,0.22f,1));
    ImGui::PushStyleColor(ImGuiCol_Tab,            ImVec4(0.12f,0.12f,0.14f,1));
    ImGui::PushStyleColor(ImGuiCol_TabDimmed,      ImVec4(0.12f,0.12f,0.14f,1));

    if (ImGui::BeginTabBar("##wltb")) {
        for (int i=0;i<(int)g_wls.size();i++) {
            if (ImGui::BeginTabItem(g_wls[i].nm)) {
                g_s.wlIdx=i;
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::Spacing();

    WList& wl = g_wls[g_s.wlIdx];
    ImGui::PushStyleColor(ImGuiCol_TableRowBg,    ImVec4(0,0,0,0));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, ImVec4(1,1,1,0.02f));
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4(0.13f,0.13f,0.16f,1));
    ImGui::PushStyleColor(ImGuiCol_Header,        ImVec4(0.17f,0.27f,0.48f,0.75f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.17f,0.27f,0.48f,0.55f));

    for (auto& grp : wl.groups) {
        ImGui::SetNextItemOpen(grp.open, ImGuiCond_Once);
        ImGui::PushStyleColor(ImGuiCol_Header,        ImVec4(0.14f,0.14f,0.17f,1));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.17f,0.17f,0.21f,1));
        grp.open = ImGui::CollapsingHeader(grp.nm);
        ImGui::PopStyleColor(2);

        if (!grp.open) continue;

        if (ImGui::BeginTable("##gt", 3,
                ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Ticker", 0, 1.6f);
            ImGui::TableSetupColumn("Price",  0, 1.2f);
            ImGui::TableSetupColumn("Chg%",   0, 1.0f);
            ImGui::TableHeadersRow();

            for (const auto& it : grp.items) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(it.sym);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextDisabled("%.2f", it.pr);
                ImGui::TableSetColumnIndex(2);
                if (it.ch>=0)
                    ImGui::TextColored(ImVec4(0.15f,0.72f,0.55f,1),"+%.2f%%",it.ch);
                else
                    ImGui::TextColored(ImVec4(0.94f,0.33f,0.31f,1),"%.2f%%",it.ch);
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
    }
    ImGui::PopStyleColor(5);

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

// ── GLFW ──────────────────────────────────────────────────────────────────────
static void glfw_err(int e, const char* m) { fprintf(stderr,"GLFW %d: %s\n",e,m); }

// ── Main ──────────────────────────────────────────────────────────────────────
int main() {
    glfwSetErrorCallback(glfw_err);
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

    GLFWwindow* win = glfwCreateWindow(1440,900,"Trading Terminal",nullptr,nullptr);
    if (!win) return 1;
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    ImGui::StyleColorsDark();
    ImGuiStyle& sty = ImGui::GetStyle();
    sty.WindowRounding  = 0; sty.ChildRounding  = 0; sty.FrameRounding  = 3;
    sty.ScrollbarRounding=3; sty.GrabRounding   = 3; sty.TabRounding    = 3;
    sty.WindowBorderSize = 0; sty.ChildBorderSize = 1; sty.ItemSpacing = ImVec2(6,4);
    sty.Colors[ImGuiCol_WindowBg]   = ImVec4(0.10f,0.10f,0.12f,1);
    sty.Colors[ImGuiCol_PopupBg]    = ImVec4(0.13f,0.13f,0.16f,1);
    sty.Colors[ImGuiCol_Separator]  = ImVec4(0.22f,0.22f,0.25f,1);
    sty.Colors[ImGuiCol_BorderShadow]= ImVec4(0,0,0,0);

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 150");

    GenBars();
    GenWatchlists();
    // Init slot tickers
    for (int i=0;i<8;i++) g_s.slots[i].tk = i % (int)IM_ARRAYSIZE(kTk);

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();

        // ESC cancels in-progress drawing
        if (g_s.drawing && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            g_s.drawing = false;
            g_s.drawSlot = -1;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // Use window size (logical pixels) for ImGui layout — NOT framebuffer size.
        // On Retina displays framebuffer is 2x the window size; ImGui works in logical coords.
        int win_w, win_h, fb_w, fb_h;
        glfwGetWindowSize(win, &win_w, &win_h);
        glfwGetFramebufferSize(win, &fb_w, &fb_h);
        float W=(float)win_w, H=(float)win_h;

        float chartX=kLeftW, chartY=kTopH;
        float chartW=W-kLeftW-kRtW, chartH=H-kTopH;

        RenderTopBar(W);
        RenderLeftPanel(H);
        RenderChartArea(chartX, chartY, chartW, chartH);
        RenderRightPanel(H, W);

        ImGui::Render();
        glViewport(0,0,fb_w,fb_h);
        glClearColor(0.07f,0.07f,0.09f,1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
