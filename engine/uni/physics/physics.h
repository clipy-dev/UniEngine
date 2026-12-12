#pragma once
#include "uni/core/types.h"

#include <box2d/box2d.h>
#include <vector>

namespace uni {

class Renderer2D;
class Physics;

enum class BodyType : uint8_t { Static, Kinematic, Dynamic };

struct BodyDef {
    BodyType type = BodyType::Dynamic;
    float angle = 0.0f;
    float density = 1.0f;
    float friction = 0.6f;
    float restitution = 0.0f;
    float linearDamping = 0.0f;
    float gravityScale = 1.0f;
    bool fixedRotation = false;
    bool bullet = false;   // 高速物體做連續碰撞偵測
    bool sensor = false;   // 只偵測重疊，不產生碰撞
    void* userData = nullptr;
    Color debugColor = Color::hex(0x7FC8F8);
};

// 物理剛體 handle。所有座標都是「像素」（引擎自動換算成公尺）。
class Body {
public:
    Body() = default;
    bool valid() const;
    Vec2 position() const;
    float angle() const;
    Vec2 velocity() const;
    void setVelocity(Vec2 v);
    void setPosition(Vec2 p, float angle = 0.0f);
    void applyImpulse(Vec2 impulse);
    void applyForce(Vec2 force);
    void* userData() const;
    b2BodyId id() const { return id_; }
    bool operator==(const Body& o) const { return B2_ID_EQUALS(id_, o.id_); }

private:
    friend class Physics;
    Physics* world_ = nullptr;
    b2BodyId id_ = b2_nullBodyId;
};

struct ContactHit {
    Body a, b;
    Vec2 point;    // 像素
    float speed;   // 像素/秒
};

struct RayHit {
    bool hit = false;
    Body body;
    Vec2 point, normal;
    float fraction = 0.0f;
};

// Box2D v3 包裝。y 軸向下（與畫面一致）。
class Physics {
public:
    explicit Physics(Vec2 gravity = {0.0f, 900.0f}, float pixelsPerMeter = 32.0f);
    ~Physics();
    Physics(const Physics&) = delete;
    Physics& operator=(const Physics&) = delete;

    Body createBox(Vec2 center, Vec2 size, const BodyDef& def = {});
    Body createCircle(Vec2 center, float radius, const BodyDef& def = {});
    void destroy(Body& b);

    // 建議用固定時間步長呼叫（在 onUpdate 中）
    void step(float dt, int subSteps = 4);

    const std::vector<ContactHit>& hits() const { return hits_; }  // 上一步的撞擊事件
    RayHit raycast(Vec2 from, Vec2 to) const;
    void debugDraw(Renderer2D& r) const;

    int bodyCount() const { return static_cast<int>(shapes_.size()); }
    float pixelsPerMeter() const { return ppm_; }
    b2WorldId world() const { return world_; }

    b2Vec2 toMeters(Vec2 p) const { return {p.x / ppm_, p.y / ppm_}; }
    Vec2 toPixels(b2Vec2 m) const { return {m.x * ppm_, m.y * ppm_}; }

private:
    struct Tracked {
        b2BodyId body;
        bool circle;
        Vec2 size;  // 方塊: 寬高；圓: 半徑放在 x
        Color color;
    };
    Body make(b2BodyId id);
    b2BodyId createBody(Vec2 center, const BodyDef& def);
    b2ShapeDef shapeDef(const BodyDef& def) const;

    b2WorldId world_;
    float ppm_;
    std::vector<Tracked> shapes_;
    std::vector<ContactHit> hits_;
};

} // namespace uni
