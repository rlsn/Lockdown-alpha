#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

// The effect op registry (docs/systems/SKILL_ARCHITECTURE.md, stage 5): one row of plain facts per ELDDemoEffectOp, so a new
// op is one row here instead of an entry in every per-op list, plus one field row per data field. The importer, the crafting
// rules (LDSkillCraft), the quantity table (LDQuantity) and DemoContent.py read these rows. What an op does (its handler, its
// formulas, its text) stays in code.
namespace LDEffectOps
{
    // What may carry the op and how the composer treats it.
    enum EFlag : uint16
    {
        // A payload a delivery folds into its release (LDSkillCraft::IsPayloadOp).
        Payload = 1 << 0,
        // A zone or one of its payloads, kept per ground layer (LDSkillCraft::IsZoneOp).
        ZoneRow = 1 << 1,
        // Only a card carries it; an active never does (DemoContent.CARD_ONLY_OPS).
        CardOnly = 1 << 2,
        // An active's op that also has a card form.
        CardToo = 1 << 3,
        // A build card authors it in its active form (DemoContent.BUILD_PAYLOAD_OPS).
        BuildPayload = 1 << 4,
        // A build card authors it in its card form (DemoContent.BUILD_MODIFIER_OPS).
        BuildModifier = 1 << 5,
        // A body (passive) card may carry it (DemoContent.FORM_OPS["body"]).
        Body = 1 << 6,
        // Its data fields are read by its own hook in the importer (LDDemoContentImport.cpp Effect), not by its field rows:
        // conditional or sub-object fields, or a rule checked between two fields.
        CustomFields = 1 << 7,
    };

    // Which distance fields of the op's row carry a quantity (LDQuantity::EffectFields): Move the distance; Radius the radius;
    // Ringed the radius and the inner or trigger ring (distance); Created the radius, the length and the wall length (extra
    // distance); Length the distance.
    enum class EFields : uint8 { None, Move, Radius, Ringed, Created, Length };

    constexpr uint8 CasterDeliveries = uint8(1u << uint8(ELDDemoTargetMode::Self)) | uint8(1u << uint8(ELDDemoTargetMode::Unit))
        | uint8(1u << uint8(ELDDemoTargetMode::DirectionProjectile)) | uint8(1u << uint8(ELDDemoTargetMode::GroundPoint));

    struct FFacts
    {
        ELDDemoEffectOp Op{};
        // The op's data name (content.json "op", native_ids.json effect_ops).
        const TCHAR* Name = nullptr;
        uint16 Flags = 0;
        // ELDDemoTargetMode bits: the deliveries whose host can deliver this payload (LDSkillCraft::Delivers).
        uint8 Deliveries = CasterDeliveries;
        // ELDSkillClause bits the op provides a skill on its own (LDSkillCraft::Clauses).
        uint16 Clauses = 0;
        // ELDSkillHost bits it gives a skill besides an area (LDSkillCraft::HostShape).
        uint8 Host = 0;
        // ELDSkillCarrier bits it sends travelling (LDSkillCraft::Carriers), and the ones its own effect rides
        // (LDSkillCraft::CarriedBy).
        uint8 Carrier = 0;
        uint8 CarriedBy = 0;
        // The fields that carry Reach and Area.
        EFields Reach = EFields::None;
        EFields Area = EFields::None;
    };

    // Every row, in native id order.
    LOCKDOWN_API TConstArrayView<FFacts> All();
    // Op's row; a row with no facts for an op the registry does not know.
    LOCKDOWN_API const FFacts& Of(ELDDemoEffectOp Op);
    // The row named Name (case-sensitive), or null.
    LOCKDOWN_API const FFacts* Find(FStringView Name);

    // A data field's kind, named after the content.schema.json definition it takes. Points, Hp, Momentum (p2), Probability,
    // Multiplier (bp), Sec and PositiveSec (ms) are fixed quantities; Cm, Speed, Angle and AttackRate positive rationals;
    // Count an integer; Flag a boolean.
    enum class EFieldKind : uint8 { Points, Hp, Momentum, Probability, Multiplier, Sec, PositiveSec, Cm, Speed, Angle, AttackRate, Count, Flag };

    // One data field of an op without CustomFields: its JSON key, kind, whether it may be absent (absent leaves the member at
    // its default), its bounds in stored units (bp, ms, p2 or the count) and the FLDDemoEffectDefinition member it lands in
    // (exactly one of Fixed, Rational, Int, Bool by kind). The importer reads an op's fields in row order.
    struct FFieldRow
    {
        ELDDemoEffectOp Op{};
        const TCHAR* Key = nullptr;
        EFieldKind Unit{};
        bool bOptional = false;
        int64 Min = 0;
        int64 Max = MAX_int64;
        int64 FLDDemoEffectDefinition::* Fixed = nullptr;
        FLDDemoRational FLDDemoEffectDefinition::* Rational = nullptr;
        int32 FLDDemoEffectDefinition::* Int = nullptr;
        bool FLDDemoEffectDefinition::* Bool = nullptr;
    };

    // Every field row, grouped by op in native id order.
    LOCKDOWN_API TConstArrayView<FFieldRow> AllFields();
    // Op's field rows in read order (none for an op without data fields or with CustomFields).
    LOCKDOWN_API TConstArrayView<FFieldRow> Fields(ELDDemoEffectOp Op);
    // The JSON unit and storage key of a fixed kind ("ratio"/"bp", ...), or null for the other kinds.
    LOCKDOWN_API const TCHAR* FixedUnit(EFieldKind Unit);
    LOCKDOWN_API const TCHAR* FixedStorage(EFieldKind Unit);
    // The JSON unit of a rational kind ("cm", ...), or null for the other kinds.
    LOCKDOWN_API const TCHAR* RationalUnit(EFieldKind Unit);

    // Phase 2E 同名双卡: a further copy's row at ShareBp of its strength (CARDS.DuplicateCopyShare). It scales the additive
    // magnitudes its field rows name: amounts (points, health, momentum), coefficients and shares (ratio fields), push, pull
    // and dash distances, and the length of a stun or a slow. Review1-A: the ops read by their own hooks (CustomFields:
    // stat_scale with build_run_hit's run-up, self_buff, empower_basic, delivery_amp, the growth and crit cards ...) scale their
    // strength terms the same way, and a barrage (rapid_fire) its follow-up share. Cadence, counts, radii, angles, speeds,
    // windows, thresholds, factors of a shape (reshape, flight), elements and costs (craft_cost, hp_cost, control_guard's kept
    // share) stay as authored. A share of 10000 or more changes nothing.
    LOCKDOWN_API void ScaleCopy(FLDDemoEffectDefinition& Effect, int64 ShareBp);
}
