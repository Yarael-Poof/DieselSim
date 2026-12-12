#include "Tune.h"

#include <algorithm>
#include <cmath>

namespace ds {

// ---------------------------------------------------------------------------
void Axis::locate(float v, int& i, float& t) const
{
    const int n = size();
    if (n <= 1 || v <= points[0]) { i = 0; t = 0.0f; return; }
    if (v >= points[(size_t) n - 1]) { i = n - 2; t = 1.0f; return; }
    int lo = 0, hi = n - 1;
    while (hi - lo > 1)
    {
        const int mid = (lo + hi) / 2;
        if (points[(size_t) mid] <= v) lo = mid; else hi = mid;
    }
    i = lo;
    t = (v - points[(size_t) lo]) / (points[(size_t) lo + 1] - points[(size_t) lo]);
}

// ---------------------------------------------------------------------------
Map2D::Map2D(std::string id_, std::string name_, std::string unit_, std::string description_,
             Axis x_, Axis y_, float minV_, float maxV_, float step_, int decimals_)
    : id(std::move(id_)), name(std::move(name_)), unit(std::move(unit_)), description(std::move(description_)),
      x(std::move(x_)), y(std::move(y_)), minV(minV_), maxV(maxV_), step(step_), decimals(decimals_)
{
    const size_t n = (size_t) nx() * (size_t) ny();
    cells.reset(new std::atomic<float>[n]);
    defaults.assign(n, 0.0f);
    for (size_t i = 0; i < n; ++i) cells[i].store(0.0f);
}

void Map2D::set(int ix, int iy, float v)
{
    cells[idx(ix, iy)].store(std::clamp(v, minV, maxV), std::memory_order_relaxed);
}

float Map2D::lookup(float xv, float yv) const
{
    int ix, iy; float tx, ty;
    x.locate(xv, ix, tx);
    y.locate(yv, iy, ty);
    const int ix1 = std::min(ix + 1, nx() - 1);
    if (is1D())
        return at(ix, 0) + (at(ix1, 0) - at(ix, 0)) * tx;
    const int iy1 = std::min(iy + 1, ny() - 1);
    const float a = at(ix, iy) + (at(ix1, iy) - at(ix, iy)) * tx;
    const float b = at(ix, iy1) + (at(ix1, iy1) - at(ix, iy1)) * tx;
    return a + (b - a) * ty;
}

void Map2D::position(float xv, float yv, float& fx, float& fy) const
{
    int ix, iy; float tx, ty;
    x.locate(xv, ix, tx);
    y.locate(yv, iy, ty);
    fx = (float) ix + (nx() > 1 ? tx : 0.0f);
    fy = (float) iy + (ny() > 1 ? ty : 0.0f);
}

void Map2D::fill(const std::function<float(float, float)>& f)
{
    for (int iy = 0; iy < ny(); ++iy)
        for (int ix = 0; ix < nx(); ++ix)
        {
            const float v = std::clamp(f(x.points[(size_t) ix], y.points[(size_t) iy]), minV, maxV);
            defaults[(size_t) idx(ix, iy)] = v;
            set(ix, iy, v);
        }
}

void Map2D::resetToStock()
{
    for (int iy = 0; iy < ny(); ++iy)
        for (int ix = 0; ix < nx(); ++ix)
            set(ix, iy, defaults[(size_t) idx(ix, iy)]);
}

// ---------------------------------------------------------------------------
Param::Param(std::string id_, std::string name_, std::string unit_, std::string group_, std::string description_,
             float minV_, float maxV_, float step_, float def_, std::vector<std::string> choices_)
    : id(std::move(id_)), name(std::move(name_)), unit(std::move(unit_)), group(std::move(group_)),
      description(std::move(description_)), minV(minV_), maxV(maxV_), step(step_), def(def_),
      choices(std::move(choices_)), value(def_)
{
}

void Param::set(float v) { value.store(std::clamp(v, minV, maxV), std::memory_order_relaxed); }

// ---------------------------------------------------------------------------
namespace {
float interp1(const std::vector<float>& xs, const std::vector<float>& ys, float v)
{
    if (v <= xs.front()) return ys.front();
    if (v >= xs.back()) return ys.back();
    for (size_t i = 0; i + 1 < xs.size(); ++i)
        if (v <= xs[i + 1])
            return ys[i] + (ys[i + 1] - ys[i]) * (v - xs[i]) / (xs[i + 1] - xs[i]);
    return ys.back();
}
} // namespace

Map2D* Tune::addMap(std::unique_ptr<Map2D> m)
{
    maps.push_back(m.get());
    ownedMaps.push_back(std::move(m));
    return maps.back();
}

Param* Tune::addParam(std::unique_ptr<Param> p)
{
    params.push_back(p.get());
    ownedParams.push_back(std::move(p));
    return params.back();
}

Map2D* Tune::findMap(const std::string& id) const
{
    for (auto* m : maps) if (m->id == id) return m;
    return nullptr;
}

Param* Tune::findParam(const std::string& id) const
{
    for (auto* p : params) if (p->id == id) return p;
    return nullptr;
}

void Tune::resetAllToStock()
{
    for (auto* m : maps) m->resetToStock();
    for (auto* p : params) p->set(p->def);
}

Tune::Tune()
{
    const Axis rpm   { "Engine speed", "rpm", { 0, 800, 1000, 1250, 1500, 1750, 2000, 2500, 3000, 3500, 4000, 4500, 5000 } };
    const Axis pedal { "Pedal", "%", { 0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 } };
    const Axis iq    { "Injection qty", "mg/str", { 0, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65 } };
    const Axis maf   { "Air mass", "mg/str", { 150, 250, 350, 450, 550, 650, 750, 850, 950, 1050, 1150 } };
    const Axis none  { "", "", { 0 } };
    const Axis crank { "Engine speed", "rpm", { 0, 100, 200, 300, 400, 500 } };

    // ---- Maps ---------------------------------------------------------------
    driverWish = addMap(std::make_unique<Map2D>("driver_wish", "Driver's wish", "mg/str",
        "Requested injection quantity from pedal position. The limiters below cut it down.",
        rpm, pedal, 0.0f, 100.0f, 0.5f, 1));
    driverWish->fill([](float, float p) { return 75.0f * std::pow(p / 100.0f, 1.25f); });

    smokeLimiter = addMap(std::make_unique<Map2D>("smoke_limiter", "Smoke limiter", "mg/str",
        "Maximum fuel for the measured air mass. Raising it makes more torque off-boost, and more smoke.",
        rpm, maf, 0.0f, 100.0f, 0.5f, 1));
    smokeLimiter->fill([](float r, float m) {
        const float lambdaMin = r < 1500.0f ? 1.35f : 1.25f;
        return m / (14.5f * lambdaMin);
    });

    // Torque limiter, boost target, duty pre-control and rail target depend on the engine:
    // applyEngine() fills them.
    torqueLimiter = addMap(std::make_unique<Map2D>("torque_limiter", "Torque limiter", "mg/str",
        "Absolute fuel ceiling vs engine speed. This sets the stock torque curve.",
        rpm, none, 0.0f, 100.0f, 0.5f, 1));

    boostTarget = addMap(std::make_unique<Map2D>("boost_target", "Boost target", "mbar abs",
        "Intake manifold pressure the boost controller aims for. 1013 = atmospheric.",
        rpm, iq, 900.0f, 3500.0f, 10.0f, 0));

    boostDutyFF = addMap(std::make_unique<Map2D>("boost_duty_ff", "Boost duty pre-control", "%",
        "Feed-forward actuator duty vs engine speed; the PID only corrects around it. "
        "Higher duty closes the VNT vanes / holds the wastegate shut.",
        rpm, none, 0.0f, 100.0f, 0.5f, 1));

    soi = addMap(std::make_unique<Map2D>("soi", "Injection timing (SOI)", "deg BTDC",
        "Start of main injection. More advance: more efficient and louder clatter, higher cylinder pressure. "
        "Retard: hotter exhaust, more turbo energy, less noise.",
        rpm, iq, -10.0f, 30.0f, 0.25f, 2));
    soi->fill([](float r, float q) { return std::min(22.0f, 1.0f + r / 1000.0f * 3.0f + q * 0.05f); });

    railTarget = addMap(std::make_unique<Map2D>("rail_target", "Rail pressure target", "bar",
        "Common-rail pressure. Higher: faster, finer injection with shorter durations, louder pump.",
        rpm, iq, 200.0f, 2200.0f, 10.0f, 0));

    egr = addMap(std::make_unique<Map2D>("egr", "EGR rate", "%",
        "Share of exhaust recirculated into the intake at part load. Lowers NOx, adds smoke.",
        rpm, iq, 0.0f, 60.0f, 1.0f, 0));
    egr->fill([](float r, float q) {
        if (r < 600.0f || r > 3200.0f) return 0.0f;
        return 30.0f * std::max(0.0f, 1.0f - q / 25.0f);
    });

    startQty = addMap(std::make_unique<Map2D>("start_qty", "Start quantity", "mg/str",
        "Fuel injected while cranking, before the engine is declared running.",
        crank, none, 0.0f, 80.0f, 0.5f, 1));
    {
        const std::vector<float> xs { 0, 100, 200, 300, 400, 500 };
        const std::vector<float> ys { 32, 32, 28, 22, 16, 12 };
        startQty->fill([=](float r, float) { return interp1(xs, ys, r); });
    }

    // ---- ECU scalars ----------------------------------------------------------
    auto P = [this](const char* id, const char* name, const char* unit, const char* group, const char* desc,
                    float mn, float mx, float step, float def, std::vector<std::string> ch = {}) {
        return addParam(std::make_unique<Param>(id, name, unit, group, desc, mn, mx, step, def, std::move(ch)));
    };

    idleRpm  = P("idle_rpm", "Idle speed", "rpm", "Idle & limiters", "Target idle speed.", 600, 1200, 10, 820);
    idleKp   = P("idle_kp", "Idle P gain", "mg/rpm", "Idle & limiters", "Idle controller proportional gain.", 0, 0.1f, 0.001f, 0.02f);
    idleKi   = P("idle_ki", "Idle I gain", "mg/rpm/s", "Idle & limiters", "Idle controller integral gain.", 0, 0.2f, 0.001f, 0.04f);
    revLimit = P("rev_limit", "Rev limit", "rpm", "Idle & limiters", "Fuel cut speed.", 3000, 5500, 50, 4800);
    revLimiterType = P("rev_limiter_type", "Limiter type", "", "Idle & limiters",
                       "Soft tapers fuel; hard cuts it completely and bounces.", 0, 1, 1, 0, { "Soft", "Hard cut" });
    limpIq   = P("limp_iq", "Limp mode fuel cap", "mg/str", "Idle & limiters", "Fuel ceiling once a fault puts the ECU in limp mode.", 10, 60, 0.5f, 22);

    maxDurationDeg = P("max_duration", "Max injection duration", "deg crank", "Injection",
                       "Duration limit. A big fuel request at high rpm is clipped here.", 10, 60, 0.5f, 42);
    injectorCal = P("injector_cal", "Injector flow calibration", "x", "Injection",
                    "What the ECU believes about injector flow. Match it to the fitted injector size.", 0.5f, 2.0f, 0.01f, 1.0f);
    pilotEnable = P("pilot_enable", "Pilot injection", "", "Injection",
                    "A small pre-injection that softens combustion. Turn it off to hear raw diesel clatter.", 0, 1, 1, 1, { "Off", "On" });
    pilotQty    = P("pilot_qty", "Pilot quantity", "mg/str", "Injection", "Pilot injection quantity.", 0.5f, 5.0f, 0.1f, 1.6f);
    pilotSep    = P("pilot_sep", "Pilot separation", "deg crank", "Injection", "Gap between pilot and main injection.", 4, 30, 0.5f, 12);
    pilotMaxRpm = P("pilot_max_rpm", "Pilot off above", "rpm", "Injection", "Pilot is disabled above this speed.", 1500, 5000, 50, 3200);
    pilotMaxIq  = P("pilot_max_iq", "Pilot off above IQ", "mg/str", "Injection", "Pilot is disabled above this fuel quantity.", 10, 70, 1, 45);

    boostKp = P("boost_kp", "Boost P gain", "%/bar", "Boost control", "Proportional gain on boost error.", 0, 200, 1, 45);
    boostKi = P("boost_ki", "Boost I gain", "%/bar/s", "Boost control", "Integral gain on boost error.", 0, 300, 1, 60);
    boostKd = P("boost_kd", "Boost D gain", "%*s/bar", "Boost control", "Derivative gain on boost error.", 0, 20, 0.1f, 1.5f);
    boostTargetMax = P("boost_target_max", "Boost target cap", "mbar abs", "Boost control",
                       "Clamp applied to the boost target map.", 1500, 3500, 10, 2400);
    svbl = P("svbl", "Single value boost limit", "mbar abs", "Boost control",
             "Hard boost ceiling. Exceeding it sets an overboost fault and puts the ECU in limp mode.", 1500, 4000, 10, 2650);
    boostDeviationMon = P("boost_dev_mon", "Boost deviation monitoring", "", "Boost control",
                          "Limp mode if actual boost stays far above target.", 0, 1, 1, 1, { "Off", "On" });

    railKp = P("rail_kp", "Rail P gain", "1/bar", "Rail pressure", "Metering valve proportional gain.", 0, 0.01f, 0.0001f, 0.002f);
    railKi = P("rail_ki", "Rail I gain", "1/bar/s", "Rail pressure", "Metering valve integral gain.", 0, 0.05f, 0.0005f, 0.01f);
    railDeviationMon = P("rail_dev_mon", "Rail deviation monitoring", "", "Rail pressure",
                         "Limp mode if rail pressure stays far below target (P0087).", 0, 1, 1, 1, { "Off", "On" });

    egrEnable = P("egr_enable", "EGR", "", "Emissions", "Exhaust gas recirculation.", 0, 1, 1, 1, { "Off", "On" });

    // ---- Hardware ---------------------------------------------------------------
    turboType  = P("turbo_type", "Turbo type", "", "Hardware",
                   "VNT: variable vanes. Wastegate: fixed turbine with a bypass flap.", 0, 1, 1, 0, { "VNT", "Wastegate" });
    turboSize  = P("turbo_size", "Turbo size", "x", "Hardware",
                   "Larger: more top-end flow, more lag.", 0.7f, 1.6f, 0.05f, 1.0f);
    wgSpring   = P("wg_spring", "Wastegate spring", "bar", "Hardware",
                   "Boost at which the wastegate actuator starts to open with 0% duty.", 0.2f, 2.0f, 0.05f, 0.6f);
    injectorSize = P("injector_size", "Injector size", "x", "Hardware",
                     "Real flow of the fitted injectors compared with stock.", 0.6f, 2.0f, 0.05f, 1.0f);
    pumpSize   = P("pump_size", "High-pressure pump size", "x", "Hardware", "Pump delivery compared with stock.", 0.5f, 2.0f, 0.05f, 1.0f);
    intercooler = P("intercooler", "Intercooler efficiency", "", "Hardware", "Charge air cooling effectiveness.", 0.3f, 0.95f, 0.01f, 0.72f);
    dpfFitted  = P("dpf", "Particulate filter (DPF)", "", "Hardware",
                   "A DPF adds backpressure and muffles the exhaust.", 0, 1, 1, 1, { "Removed", "Fitted" });
    muffler    = P("muffler", "Exhaust", "", "Hardware", "Silencer type.", 0, 2, 1, 0, { "Stock", "Sport", "Straight pipe" });
    cylImbalance = P("cyl_imbalance", "Cylinder imbalance", "%", "Hardware",
                     "Injector-to-injector variation, felt as uneven idle and heard as a lumpier exhaust.", 0, 25, 0.5f, 3);
    n75Freq    = P("n75_freq", "N75 valve PWM frequency", "Hz", "Hardware", "Boost solenoid switching frequency.", 5, 300, 1, 18);

    applyEngine(0);
}

void Tune::applyEngine(int index)
{
    const EngineSpec& e = engineSpec(index);

    torqueLimiter->fill([&](float r, float) { return e.torqueLimiter.at(r); });
    boostTarget->fill([&](float r, float q) {
        const float load = std::pow(std::min(1.0f, q / 45.0f), 1.2f);
        return 1013.0f + load * e.boostCurve.at(r);
    });
    boostDutyFF->fill([&](float r, float) { return e.boostDutyFF.at(r); });
    railTarget->fill([&](float r, float q) {
        return std::min(e.railMax, 230.0f + q * 12.0f + std::max(0.0f, r - 800.0f) * 0.2f);
    });

    // Engine-specific stock values for scalars; everything else goes back to its default too,
    // since a tune for one engine means nothing on another.
    idleRpm->def = e.idleRpm;
    revLimit->def = e.revLimit;
    boostTargetMax->def = e.boostTargetMax;
    svbl->def = e.svbl;
    for (auto* m : maps) m->resetToStock();
    for (auto* p : params) p->set(p->def);

    engine.store(std::clamp(index, 0, engineCount() - 1), std::memory_order_release);
}

} // namespace ds
