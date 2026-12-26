#include "effects.h"

#include "convert.h"

#include <cmath>

namespace talos {

namespace {

// An expendable for the air, from the United States, of the category that Iris shows as a flare.
rpr::EntityTypeStruct flareType()
{
    rpr::EntityTypeStruct t;
    t.entityKind = 8;
    t.domain = 2;
    t.countryCode = 225;
    t.category = 2;
    t.subcategory = 1;
    return t;
}

// Aircraft count from one, flares and shots from here, so that they do not take each other's number.
std::uint16_t numberOf(std::uint32_t id) { return static_cast<std::uint16_t>(10000 + id % 25000); }
std::uint16_t numberOfShot(std::uint32_t id) { return static_cast<std::uint16_t>(35000 + id % 25000); }

} // namespace

// The missile is the one that Iris has a model of, the bullet is of no particular type.
rpr::EntityTypeStruct typeOf(flight::Shot::Kind kind)
{
    rpr::EntityTypeStruct t;
    t.entityKind = 2;
    t.domain = 1;
    t.category = 2;
    if (kind == flight::Shot::Kind::missile) {
        t.countryCode = 225;
        t.category = 1;
        t.subcategory = 1;
        t.specific = 3;
    }
    return t;
}

std::string nameOf(const flight::Shot& shot)
{
    return (shot.kind == flight::Shot::Kind::missile ? "missile_" : "bullet_") + std::to_string(shot.id);
}

rpr::EventIdentifierStruct eventOf(const flight::Shot& shot)
{
    rpr::EventIdentifierStruct event;
    event.eventCount = shot.salvo;
    event.issuingObjectIdentifier = shot.from;
    return event;
}

FlareEntity::FlareEntity(std::uint32_t id)
    : ExpendablesBase("flare_" + std::to_string(id), flareType(), identifier(numberOf(id)), flareType())
{
}

void FlareEntity::show(const flight::Flare& flare, double late)
{
    setNextSpatial(spatialOf({flare.position, flare.velocity, flare.acceleration}, late));
}

ShotEntity::ShotEntity(const flight::Shot& shot)
    : MunitionBase(nameOf(shot), typeOf(shot.kind), identifier(numberOfShot(shot.id)), typeOf(shot.kind))
{
}

void ShotEntity::show(const flight::Shot& shot, double late)
{
    // A bullet flies straight on, so its first position says it all, and there can be hundreds of them.
    if (shown_ && shot.kind == flight::Shot::Kind::bullet) return;
    shown_ = true;
    // The nose points where it goes.
    const flight::Vec3& v = shot.velocity;
    setNextSpatial(spatialOf({shot.position, v, {}, std::atan2(v.y, v.x), std::atan2(-v.z, std::hypot(v.x, v.y))}, late));
}

rpr::EventIdentifierStruct Detonations::nextEvent()
{
    if (++count_ == 0) count_ = 1; // the standard counts from one
    rpr::EventIdentifierStruct event;
    event.eventCount = count_;
    event.issuingObjectIdentifier = getName();
    return event;
}

void Detonations::tell(const flight::Crash& crash)
{
    // No munition is involved, so its type stays empty. The one that was hit is the target.
    const bool ground = crash.aircraft.size() == 1;
    tell(nextEvent(), crash.position, crash.velocity,
         ground ? rpr::DetonationResultCodeEnum8::groundImpact : rpr::DetonationResultCodeEnum8::entityImpact, {},
         crash.aircraft.front(), ground ? std::string() : crash.aircraft.back());
}

void Detonations::tell(const flight::Impact& impact)
{
    const flight::Shot& shot = impact.shot;
    tell(eventOf(shot), shot.position, shot.velocity,
         shot.kind == flight::Shot::Kind::missile ? rpr::DetonationResultCodeEnum8::heHitMedium
                                                  : rpr::DetonationResultCodeEnum8::heHitSmall,
         typeOf(shot.kind), shot.from, impact.hit, nameOf(shot));
}

void Detonations::tell(const flight::GeoPoint& position, BlastSize size)
{
    rpr::EntityTypeStruct munition;
    munition.entityKind = 2; // a munition, of no particular type
    const auto result = size == BlastSize::small   ? rpr::DetonationResultCodeEnum8::heHitSmall
                        : size == BlastSize::large ? rpr::DetonationResultCodeEnum8::heHitLarge
                                                   : rpr::DetonationResultCodeEnum8::heHitMedium;
    tell(nextEvent(), position, {}, result, munition, {}, {});
}

void Detonations::tell(const rpr::EventIdentifierStruct& event, const flight::GeoPoint& position, const flight::Vec3& velocity, rpr::DetonationResultCodeEnum8 result,
                       const rpr::EntityTypeStruct& munition, const std::string& from, const std::string& target,
                       const std::string& object)
{
    munitionDetonation({}, locationOf(position), result, event, from, velocityOf(velocity, position), rpr::FuseTypeEnum16::other, object, munition, 1, 0, {}, target,
                       rpr::WarheadTypeEnum16::other);
}

} // namespace talos
