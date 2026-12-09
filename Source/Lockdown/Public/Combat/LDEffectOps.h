#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

// The effect op registry (docs/systems/SKILL_ARCHITECTURE.md, stage 5): one row of plain facts per ELDDemoEffectOp, so a new
// op is one row here instead of an entry in every per-op list. The importer, the crafting rules (LDSkillCraft), the quantity
// table (LDQuantity) and DemoContent.py read these rows. What an op does (its handler, its formulas, its text) stays in code.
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
}
