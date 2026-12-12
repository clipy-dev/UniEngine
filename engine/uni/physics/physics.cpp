#include "uni/physics/physics.h"
#include "uni/render/renderer2d.h"

#include <algorithm>

namespace uni {

// ============================================================ Body

bool Body::valid() const { return world_ && b2Body_IsValid(id_); }
Vec2 Body::position() const { return valid() ? world_->toPixels(b2Body_GetPosition(id_)) : Vec2{}; }
float Body::angle() const { return valid() ? b2Rot_GetAngle(b2Body_GetRotation(id_)) : 0.0f; }
Vec2 Body::velocity() const { return valid() ? world_->toPixels(b2Body_GetLinearVelocity(id_)) : Vec2{}; }
void* Body::userData() const { return valid() ? b2Body_GetUserData(id_) : nullptr; }

void Body::setVelocity(Vec2 v) {
    if (valid()) b2Body_SetLinearVelocity(id_, world_->toMeters(v));
}

void Body::setPosition(Vec2 p, float a) {
    if (valid()) b2Body_SetTransform(id_, world_->toMeters(p), b2MakeRot(a));
}

void Body::applyImpulse(Vec2 impulse) {
    if (valid()) b2Body_ApplyLinearImpulseToCenter(id_, world_->toMeters(impulse), true);
}

void Body::applyForce(Vec2 force) {
    if (valid()) b2Body_ApplyForceToCenter(id_, world_->toMeters(force), true);
}

// ============================================================ Physics

Physics::Physics(Vec2 gravity, float pixelsPerMeter) : ppm_(pixelsPerMeter) {
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity = {gravity.x / ppm_, gravity.y / ppm_};
    def.hitEventThreshold = 1.0f;  // m/s
    world_ = b2CreateWorld(&def);
}

Physics::~Physics() { b2DestroyWorld(world_); }

Body Physics::make(b2BodyId id) {
    Body b;
    b.world_ = this;
    b.id_ = id;
    return b;
}

b2BodyId Physics::createBody(Vec2 center, const BodyDef& d) {
    b2BodyDef bd = b2DefaultBodyDef();
    bd.type = d.type == BodyType::Static ? b2_staticBody : d.type == BodyType::Kinematic ? b2_kinematicBody : b2_dynamicBody;
    bd.position = toMeters(center);
    bd.rotation = b2MakeRot(d.angle);
    bd.linearDamping = d.linearDamping;
    bd.gravityScale = d.gravityScale;
    bd.fixedRotation = d.fixedRotation;
    bd.isBullet = d.bullet;
    bd.userData = d.userData;
    return b2CreateBody(world_, &bd);
}

b2ShapeDef Physics::shapeDef(const BodyDef& d) const {
    b2ShapeDef sd = b2DefaultShapeDef();
    sd.density = d.density;
    sd.material.friction = d.friction;
    sd.material.restitution = d.restitution;
    sd.isSensor = d.sensor;
    sd.enableHitEvents = true;
    return sd;
}

Body Physics::createBox(Vec2 center, Vec2 size, const BodyDef& d) {
    b2BodyId id = createBody(center, d);
    b2ShapeDef sd = shapeDef(d);
    b2Polygon box = b2MakeBox(size.x * 0.5f / ppm_, size.y * 0.5f / ppm_);
    b2CreatePolygonShape(id, &sd, &box);
    shapes_.push_back({id, false, size, d.debugColor});
    return make(id);
}

Body Physics::createCircle(Vec2 center, float radius, const BodyDef& d) {
    b2BodyId id = createBody(center, d);
    b2ShapeDef sd = shapeDef(d);
    b2Circle c{{0.0f, 0.0f}, radius / ppm_};
    b2CreateCircleShape(id, &sd, &c);
    shapes_.push_back({id, true, {radius, radius}, d.debugColor});
    return make(id);
}

void Physics::destroy(Body& b) {
    if (!b.valid()) return;
    shapes_.erase(std::remove_if(shapes_.begin(), shapes_.end(), [&](const Tracked& t) { return B2_ID_EQUALS(t.body, b.id_); }),
                  shapes_.end());
    b2DestroyBody(b.id_);
    b = Body{};
}

void Physics::step(float dt, int subSteps) {
    b2World_Step(world_, dt, subSteps);
    hits_.clear();
    const b2ContactEvents ev = b2World_GetContactEvents(world_);
    for (int i = 0; i < ev.hitCount; ++i) {
        const b2ContactHitEvent& h = ev.hitEvents[i];
        if (!b2Shape_IsValid(h.shapeIdA) || !b2Shape_IsValid(h.shapeIdB)) continue;
        hits_.push_back({make(b2Shape_GetBody(h.shapeIdA)), make(b2Shape_GetBody(h.shapeIdB)), toPixels(h.point),
                         h.approachSpeed * ppm_});
    }
}

RayHit Physics::raycast(Vec2 from, Vec2 to) const {
    RayHit out;
    const b2RayResult r = b2World_CastRayClosest(world_, toMeters(from), toMeters(to - from), b2DefaultQueryFilter());
    if (!r.hit) return out;
    out.hit = true;
    out.body = const_cast<Physics*>(this)->make(b2Shape_GetBody(r.shapeId));
    out.point = toPixels(r.point);
    out.normal = {r.normal.x, r.normal.y};
    out.fraction = r.fraction;
    return out;
}

void Physics::debugDraw(Renderer2D& r) const {
    for (const Tracked& t : shapes_) {
        if (!b2Body_IsValid(t.body)) continue;
        const Vec2 p = toPixels(b2Body_GetPosition(t.body));
        const bool awake = b2Body_IsAwake(t.body);
        const Color c = t.color.withAlpha(awake ? 140 : 70);
        if (t.circle) {
            r.circle(p, t.size.x, c);
            const float a = b2Rot_GetAngle(b2Body_GetRotation(t.body));
            r.line(p, p + Vec2{std::cos(a), std::sin(a)} * t.size.x, 1.0f, colors::White.withAlpha(200));
        } else {
            r.rotatedRect(p, t.size, b2Rot_GetAngle(b2Body_GetRotation(t.body)), c);
        }
    }
}

} // namespace uni
