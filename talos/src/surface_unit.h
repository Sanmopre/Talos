#pragma once

#include "surface_entity.h"

#include "stl/talos/surface.stl.h"

#include "surface/ais.h"
#include "surface/unit.h"

#include <functional>
#include <memory>

namespace talos {

SurfaceModel describe(const surface::Model& model);

// Takes the orders for one ship or vehicle and shows what it does. Somebody may still hold it when it is off the bus, so the unit itself can go first.
class SurfaceUnitImpl final : public SurfaceUnitBase {
    SEN_NOCOPY_NOMOVE(SurfaceUnitImpl)

public:
    // `whyNot` tells why nobody takes orders now, or nothing. `isThere` tells whether somebody with that name exists.
    SurfaceUnitImpl(std::unique_ptr<surface::Unit> unit, Team team, std::uint16_t number, const surface::Coast& coast, std::function<std::string()> whyNot,
                    std::function<bool(const std::string&)> isThere);
    ~SurfaceUnitImpl() override = default;

    surface::Unit& unit() { return *unit_; }
    const std::shared_ptr<sen::NativeObject>& entity() const { return entity_->object(); }
    // What it tells by AIS, or nothing if it keeps quiet.
    const surface::AisReport* papers() const { return ais_ ? &papers_ : nullptr; }

    // The position goes out every time, the rest when asked.
    void show(bool track, bool gauges);
    void retire() { retired_ = true; }

protected:
    Reply steerImpl(f64 headingDeg, f64 speedKt) override;
    Reply setSpeedImpl(f64 speedKt) override;
    Reply followRouteImpl(const SurfaceRoute& route, bool repeat) override;
    Reply followImpl(const std::string& leader, f64 rightM, f64 behindM) override;
    Reply holdPositionImpl(f64 latitudeDeg, f64 longitudeDeg) override;
    Reply anchorImpl() override;
    Reply stopImpl() override;
    Reply aimImpl(f64 bearingDeg, f64 elevationDeg) override;
    Reply stowImpl() override;
    Reply setLightsImpl(const SurfaceLights& lights) override;
    Reply openHatchImpl(bool open) override;
    Reply setAisImpl(bool on) override;
    Reply failImpl(const SurfaceFailure& failure, u32 engine) override;
    Reply repairImpl() override;

private:
    Reply tell(std::initializer_list<double> numbers, const std::function<surface::Reply()>& order);
    void showDuty();

    std::unique_ptr<surface::Unit> unit_;
    std::unique_ptr<SurfaceEntity> entity_;
    const surface::Coast& coast_;
    std::function<std::string()> whyNot_;
    std::function<bool(const std::string&)> isThere_;
    surface::AisReport papers_;
    bool ais_ = false, retired_ = false;
};

} // namespace talos
