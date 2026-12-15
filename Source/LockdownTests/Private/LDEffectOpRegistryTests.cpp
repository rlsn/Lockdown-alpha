#include "Combat/LDEffectOps.h"
#include "Combat/LDReleaseQuantity.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDDemoContentJson.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// The effect op registry (docs/systems/SKILL_ARCHITECTURE.md, stage 5). Complete: one row per op of native_ids.json (which
// DemoContent.py checks against the ELDDemoEffectOp enum), no op or name twice. Consistent: over the ops that existed when the
// registry replaced the per-op switches and masks, the registry and the functions that read it answer exactly as those did.
namespace LDEffectOpRegistryDetail
{
    // The pre-registry answers (LDSkillCraft::IsPayloadOp, IsZoneOp, Delivers, HostShape, Carriers, CarriedBy, Clauses;
    // LDQuantity::EffectFields; the importer's CardOnlyOps, CardOps, BuildModifierOps and FormOps), op by op. A bare name
    // has the fact; name=A|B has those bits; Known lists the ops they cover. A deliberate change edits its line.
    struct FExpected { const TCHAR* Fact; const TCHAR* Table; };
    const FExpected Expected[] = {
        {TEXT("Payload"),
            TEXT("damage shield dash slow stun dispel_slow knockback zone zone_slow zone_damage breach burn zone_burn ")
            TEXT("contact_trap wet electrify chain_bounce zone_wet projectile_pierce pull momentum_gain momentum_steal ")
            TEXT("dash_back self_buff rot chill bag heal swap cleanse hp_damage flight projectile_return wall_bounce ")
            TEXT("reflect_stance displace_resist bleed control_guard all_in slide_on lock_break impact_magic ")
            TEXT("tally_double push_crash push_transfer push_rebound tether projectile_fan tape demolish escort_bag ")
            TEXT("leap flop low_hp_amp ground_mark charge shield_store zone_attach creation_burst share_yield ")
            TEXT("link_line tab blink_back home_turf projectile_carry ")},
        {TEXT("ZoneRow"),
            TEXT("zone zone_slow zone_damage zone_burn zone_wet ")},
        {TEXT("CardOnly"),
            TEXT("lifesteal thorns triggered_shield basic_element idle_ready_amp knockback_impact skill_lifesteal ")
            TEXT("hit_haste_other setup_mark reaction_haste combo_momentum basic_cooldown_cut combo_skill_hit ")
            TEXT("combo_knockback combo_double overcap_extra_hit basic_ap_rider focus_attack_speed skill_hit_momentum ")
            TEXT("auto_recast skill_damage_factor hp_cost skill_ad_rider skill_growth skill_element dash_contact_reset ")
            TEXT("dash_split dash_phase takedown_reset last_stand reaction_momentum reaction_element skill_crit ")
            TEXT("lifesteal_skills armor_to_hp overheal_shield missing_hp_attack_speed haste_momentum kill_growth ")
            TEXT("control_growth idle_charge element_aura element_keep reaction_factor burn_cap dash_ice ")
            TEXT("ground_relocate double_stall ground_growth basic_projectile combo_sweep combo_cast speed_factor ")
            TEXT("hit_growth control_amp reshape shield_spend recent_cast_amp dash_ram tally brain_speed ")
            TEXT("spellblade_echo heavy_mallet projectile_flight_amp eagle_stance runaway_train skate_blade ")
            TEXT("tonnage_crush hulking_presence iron_hedgehog fuel_the_fire rogue_works martial_scholar craft_cost ")
            TEXT("delivery_amp bag_burst crit_heal armor_to_ad hit_refund stat_scale flight projectile_return ")
            TEXT("wall_bounce reflect_stance displace_resist bleed control_guard all_in slide_on lock_break ")
            TEXT("impact_magic tally_double push_crash push_transfer push_rebound tether projectile_fan tape demolish ")
            TEXT("escort_bag leap flop low_hp_amp ground_mark charge shield_store zone_attach creation_burst ")
            TEXT("share_yield link_line tab blink_back home_turf projectile_carry shield_damage chase_steal ")
            TEXT("element_handoff juggle bulk_shove hp_paid_damage ")
            TEXT("rapid_fire sweet_spot head_on hp_lead guard_rebound crowd_surge quick_wit ")},
        {TEXT("CardToo"),
            TEXT("empower_basic breach burn shield_burst_break hp_damage ")},
        {TEXT("BuildPayload"),
            TEXT("damage shield dash slow stun dispel_slow knockback zone zone_slow zone_damage breach burn zone_burn ")
            TEXT("contact_trap wet electrify chain_bounce zone_wet projectile_pierce pull momentum_gain momentum_steal ")
            TEXT("dash_back self_buff rot chill bag heal swap cleanse hp_damage ")},
        {TEXT("BuildModifier"),
            TEXT("skill_lifesteal hit_haste_other setup_mark reaction_haste auto_recast skill_damage_factor hp_cost ")
            TEXT("skill_growth skill_element takedown_reset reaction_momentum reaction_element overheal_shield ")
            TEXT("element_keep reaction_factor burn_cap double_stall control_amp reshape shield_spend recent_cast_amp ")
            TEXT("projectile_flight_amp fuel_the_fire craft_cost delivery_amp hit_refund stat_scale flight ")
            TEXT("projectile_return wall_bounce reflect_stance displace_resist bleed control_guard all_in slide_on ")
            TEXT("lock_break impact_magic tally_double push_crash push_transfer push_rebound tether projectile_fan ")
            TEXT("tape demolish escort_bag leap flop low_hp_amp ground_mark charge shield_store zone_attach ")
            TEXT("creation_burst share_yield link_line tab blink_back home_turf projectile_carry shield_damage ")
            TEXT("chase_steal element_handoff juggle bulk_shove hp_paid_damage ")
            TEXT("rapid_fire sweet_spot head_on hp_lead guard_rebound crowd_surge quick_wit ")},
        {TEXT("Body"),
            TEXT("lifesteal empower_basic thorns triggered_shield breach knockback_impact shield_burst_break ")
            TEXT("combo_momentum basic_cooldown_cut combo_skill_hit combo_knockback combo_double overcap_extra_hit ")
            TEXT("basic_ap_rider focus_attack_speed dash_contact_reset dash_split dash_phase takedown_reset last_stand ")
            TEXT("reaction_momentum reaction_element skill_crit lifesteal_skills armor_to_hp overheal_shield ")
            TEXT("missing_hp_attack_speed haste_momentum kill_growth control_growth idle_charge element_aura ")
            TEXT("element_keep reaction_factor burn_cap dash_ice ground_relocate double_stall ground_growth ")
            TEXT("basic_projectile combo_sweep combo_cast speed_factor hit_growth control_amp dash_ram tally ")
            TEXT("brain_speed spellblade_echo heavy_mallet projectile_flight_amp eagle_stance runaway_train ")
            TEXT("skate_blade tonnage_crush hulking_presence iron_hedgehog rogue_works martial_scholar delivery_amp ")
            TEXT("bag_burst crit_heal armor_to_ad chase_steal fuel_the_fire hp_damage bleed tally_double ")},
        {TEXT("DeliversSelf"),
            TEXT("damage shield dash slow stun dispel_slow knockback zone zone_slow zone_damage breach burn zone_burn ")
            TEXT("contact_trap wet electrify zone_wet projectile_pierce pull momentum_gain momentum_steal dash_back ")
            TEXT("self_buff rot chill bag heal cleanse hp_damage projectile_return wall_bounce reflect_stance ")
            TEXT("displace_resist bleed control_guard all_in slide_on lock_break impact_magic tally_double push_crash ")
            TEXT("push_transfer push_rebound demolish escort_bag flop low_hp_amp ground_mark charge shield_store ")
            TEXT("zone_attach creation_burst share_yield link_line tab blink_back home_turf ")},
        {TEXT("DeliversUnit"),
            TEXT("damage shield dash slow stun dispel_slow knockback zone zone_slow zone_damage breach burn zone_burn ")
            TEXT("contact_trap wet electrify chain_bounce zone_wet projectile_pierce pull momentum_gain momentum_steal ")
            TEXT("dash_back self_buff rot chill bag heal swap cleanse hp_damage projectile_return wall_bounce ")
            TEXT("reflect_stance displace_resist bleed control_guard all_in slide_on lock_break impact_magic ")
            TEXT("tally_double push_crash push_transfer push_rebound tether tape escort_bag leap flop low_hp_amp ")
            TEXT("ground_mark charge shield_store zone_attach creation_burst share_yield link_line tab blink_back ")
            TEXT("home_turf ")},
        {TEXT("DeliversDirectionProjectile"),
            TEXT("damage shield dash slow stun dispel_slow knockback zone zone_slow zone_damage breach burn zone_burn ")
            TEXT("contact_trap wet electrify chain_bounce zone_wet projectile_pierce pull momentum_gain momentum_steal ")
            TEXT("dash_back self_buff rot chill bag heal swap cleanse hp_damage flight projectile_return wall_bounce ")
            TEXT("reflect_stance displace_resist bleed control_guard all_in slide_on lock_break impact_magic ")
            TEXT("tally_double push_crash push_transfer push_rebound tether projectile_fan tape demolish escort_bag ")
            TEXT("flop low_hp_amp ground_mark charge shield_store zone_attach creation_burst share_yield link_line tab ")
            TEXT("blink_back home_turf projectile_carry ")},
        {TEXT("DeliversGroundPoint"),
            TEXT("damage shield dash slow stun dispel_slow knockback zone zone_slow zone_damage breach burn zone_burn ")
            TEXT("contact_trap wet electrify zone_wet projectile_pierce pull momentum_gain momentum_steal dash_back ")
            TEXT("self_buff rot chill bag heal cleanse hp_damage projectile_return wall_bounce reflect_stance ")
            TEXT("displace_resist bleed control_guard all_in slide_on lock_break impact_magic tally_double push_crash ")
            TEXT("push_transfer push_rebound projectile_fan tape demolish escort_bag leap flop low_hp_amp ground_mark ")
            TEXT("charge shield_store zone_attach creation_burst share_yield link_line tab blink_back home_turf ")},
        {TEXT("SelfMove"),
            TEXT("dash dash_back leap ")},
        {TEXT("Ram"),
            TEXT("dash leap ")},
        {TEXT("Carriers"),
            TEXT("dash=Dash knockback=Knock pull=Knock dash_back=Recoil bag=Bag leap=Leap ")},
        {TEXT("CarriedBy"),
            TEXT("projectile_pierce=Flight|Knock|Dash projectile_flight_amp=Flight|Knock|Bag|Dash|Leap ")
            TEXT("projectile_return=Flight|Knock|Bag|Dash|Leap|Recoil wall_bounce=Flight|Bag push_rebound=Knock|Bag ")},
        {TEXT("Clauses"),
            TEXT("damage=Damage shield=Shield|SelfGain dash=SelfMove slow=Slow stun=HardControl knockback=Displace ")
            TEXT("zone=Zone|Creation|Anchor zone_slow=Slow zone_damage=Damage burn=Element|Burn zone_burn=Element|Burn ")
            TEXT("contact_trap=Trap|Creation|Anchor|Zone wet=Element electrify=Element zone_wet=Element pull=Displace ")
            TEXT("dash_back=SelfMove self_buff=SelfGain rot=Element chill=Element ")
            TEXT("bag=Bag|Creation|Anchor|Zone|Displace heal=SelfGain hp_damage=Damage bleed=Damage tape=Creation|Zone ")
            TEXT("leap=SelfMove ground_mark=Zone|Element link_line=Creation|Anchor|Zone ")},
        {TEXT("Reach"),
            TEXT("dash=Move dash_back=Move ")},
        {TEXT("Area"),
            TEXT("self_area=Radius zone=Radius ground_impact=Ringed contact_trap=Ringed chain_bounce=Radius ")
            TEXT("bag=Created tape=Length escort_bag=Radius shield_store=Radius creation_burst=Radius link_line=Radius ")},
        {TEXT("Known"),
            TEXT("damage shield lifesteal dash slow self_area stun empower_basic thorns triggered_shield dispel_slow ")
            TEXT("knockback zone zone_slow zone_damage breach burn zone_burn ground_impact contact_trap wet electrify ")
            TEXT("chain_bounce zone_wet basic_element idle_ready_amp knockback_impact skill_lifesteal ")
            TEXT("projectile_pierce hit_haste_other setup_mark reaction_haste pull momentum_gain momentum_steal ")
            TEXT("dash_back self_buff shield_burst_break combo_momentum basic_cooldown_cut combo_skill_hit ")
            TEXT("combo_knockback combo_double overcap_extra_hit basic_ap_rider focus_attack_speed skill_hit_momentum ")
            TEXT("auto_recast skill_damage_factor hp_cost skill_ad_rider skill_growth skill_element dash_contact_reset ")
            TEXT("dash_split dash_phase takedown_reset last_stand reaction_momentum reaction_element skill_crit ")
            TEXT("lifesteal_skills armor_to_hp overheal_shield missing_hp_attack_speed haste_momentum kill_growth ")
            TEXT("control_growth idle_charge element_aura element_keep reaction_factor burn_cap rot chill dash_ice ")
            TEXT("ground_relocate double_stall ground_growth bag basic_projectile combo_sweep combo_cast speed_factor ")
            TEXT("hit_growth control_amp reshape shield_spend recent_cast_amp dash_ram tally brain_speed ")
            TEXT("spellblade_echo heavy_mallet projectile_flight_amp eagle_stance runaway_train skate_blade ")
            TEXT("tonnage_crush hulking_presence iron_hedgehog fuel_the_fire rogue_works martial_scholar craft_cost ")
            TEXT("heal delivery_amp bag_burst crit_heal armor_to_ad swap cleanse hp_damage hit_refund stat_scale ")
            TEXT("flight projectile_return wall_bounce reflect_stance displace_resist bleed control_guard all_in ")
            TEXT("slide_on lock_break impact_magic tally_double push_crash push_transfer push_rebound tether ")
            TEXT("projectile_fan tape demolish escort_bag leap flop low_hp_amp ground_mark charge shield_store ")
            TEXT("zone_attach creation_burst share_yield link_line tab blink_back home_turf projectile_carry ")
            TEXT("shield_damage chase_steal element_handoff juggle bulk_shove hp_paid_damage ")
            TEXT("rapid_fire sweet_spot head_on hp_lead guard_rebound crowd_surge quick_wit ")},
    };

    const TCHAR* const CarrierNames[] = {TEXT("Flight"), TEXT("Knock"), TEXT("Bag"), TEXT("Dash"), TEXT("Leap"), TEXT("Recoil")};
    const TCHAR* const ClauseNames[] = {TEXT("Damage"), TEXT("Displace"), TEXT("HardControl"), TEXT("Slow"), TEXT("Element"),
        TEXT("Zone"), TEXT("Bag"), TEXT("Trap"), TEXT("Creation"), TEXT("Projectile"), TEXT("Shield"), TEXT("SelfMove"),
        TEXT("Burn"), TEXT("SelfGain"), TEXT("Anchor"), TEXT("Flies")};
    static_assert(UE_ARRAY_COUNT(ClauseNames) == int32(ELDSkillClause::Count));
    // The fields a quantity reads, as one code: none, the distance (a move or a length), the radius, the radius and its ring,
    // and a creation's radius, length and wall length.
    const TCHAR* const FieldKinds[] = {TEXT("None"), TEXT("Move"), TEXT("Radius"), TEXT("Ringed"), TEXT("Created"), TEXT("Length")};
    constexpr uint32 FieldCodes[] = {0, 1, 2, 3, 4, 1};

    const TCHAR* TableOf(const TCHAR* Fact)
    {
        for (const FExpected& Entry : Expected) { if (FCString::Strcmp(Entry.Fact, Fact) == 0) { return Entry.Table; } }
        return TEXT("");
    }

    // Name -> value: 1 for a bare name, the OR of the named bits (or the field code) after '='.
    TMap<FString, uint32> Parse(const TCHAR* Fact, TConstArrayView<const TCHAR*> Names = {}, bool bFields = false)
    {
        TMap<FString, uint32> Out;
        TArray<FString> Words;
        FString(TableOf(Fact)).ParseIntoArrayWS(Words);
        for (const FString& Word : Words)
        {
            FString Name, Value;
            if (!Word.Split(TEXT("="), &Name, &Value)) { Out.Add(Word, 1); continue; }
            TArray<FString> Parts;
            Value.ParseIntoArray(Parts, TEXT("|"));
            uint32 Bits = 0;
            for (const FString& Part : Parts)
            {
                for (int32 Index = 0; Index < Names.Num(); ++Index)
                {
                    if (Part.Equals(Names[Index], ESearchCase::CaseSensitive)) { Bits |= bFields ? FieldCodes[Index] : 1u << Index; }
                }
            }
            Out.Add(Name, Bits);
        }
        return Out;
    }

    FLDDemoEffectDefinition Row(ELDDemoEffectOp Op)
    {
        FLDDemoEffectDefinition Effect;
        Effect.Opcode = static_cast<uint16>(Op);
        return Effect;
    }

    uint32 FieldCode(TConstArrayView<LDQuantity::FCmField> Fields)
    {
        using E = FLDDemoEffectDefinition;
        FString Letters;
        for (const LDQuantity::FCmField Field : Fields)
        {
            Letters += Field == &E::RadiusCm ? TEXT("R") : Field == &E::DistanceCm ? TEXT("D") : Field == &E::ExtraDistanceCm ? TEXT("X") : TEXT("?");
        }
        return Letters.IsEmpty() ? 0 : Letters == TEXT("D") ? 1 : Letters == TEXT("R") ? 2 : Letters == TEXT("RD") ? 3
            : Letters == TEXT("RDX") ? 4 : 99;
    }

    void Compare(FAutomationTestBase& Test, const TCHAR* Fact, const TCHAR* Source, TConstArrayView<ELDDemoEffectOp> Ops,
        const TMap<FString, uint32>& Want, TFunctionRef<uint32(ELDDemoEffectOp)> Got)
    {
        for (const ELDDemoEffectOp Op : Ops)
        {
            const TCHAR* Name = LDEffectOps::Of(Op).Name;
            const uint32 Expect = Want.FindRef(Name), Actual = Got(Op);
            if (Expect != Actual) { Test.AddError(FString::Printf(TEXT("%s (%s): %s should be %u, is %u"), Fact, Source, Name, Expect, Actual)); }
        }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEffectOpRegistryCompleteTest, "Lockdown.Rules.SkillArchitecture.EffectOpRegistry.Complete",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEffectOpRegistryCompleteTest::RunTest(const FString& Parameters)
{
    FString Text;
    TSharedPtr<FJsonObject> Root;
    const TSharedPtr<FJsonObject>* Ids = nullptr;
    if (!TestTrue(TEXT("native_ids.json reads"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("SourceData/Demo/native_ids.json")))
        && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid() && Root->TryGetObjectField(TEXT("effect_ops"), Ids)))
    {
        return false;
    }
    TestEqual(TEXT("One row per native effect op"), LDEffectOps::All().Num(), (*Ids)->Values.Num());
    TSet<int32> Seen;
    TSet<FString> Names;
    int32 Previous = 0;
    for (const LDEffectOps::FFacts& Facts : LDEffectOps::All())
    {
        const int32 Id = int32(Facts.Op);
        int32 Number = -1;
        bool bOp = false, bName = false;
        Seen.Add(Id, &bOp);
        Names.Add(Facts.Name, &bName);
        TestTrue(FString::Printf(TEXT("%s is a native effect op with its own id %d"), Facts.Name, Id),
            (*Ids)->TryGetNumberField(Facts.Name, Number) && Number == Id);
        TestTrue(FString::Printf(TEXT("%s: one row per op and per name, in id order"), Facts.Name), !bOp && !bName && Id > Previous);
        TestTrue(FString::Printf(TEXT("%s is found by its op and its name"), Facts.Name),
            &LDEffectOps::Of(Facts.Op) == &Facts && LDEffectOps::Find(Facts.Name) == &Facts);
        Previous = Id;
    }
    // A retired id has no row.
    TestTrue(TEXT("An unknown op has no facts"), LDEffectOps::Of(ELDDemoEffectOp(3)).Name == nullptr && LDEffectOps::Of(ELDDemoEffectOp(3)).Flags == 0
        && LDEffectOps::Find(TEXT("no_such_op")) == nullptr);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEffectOpRegistryConsistentTest, "Lockdown.Rules.SkillArchitecture.EffectOpRegistry.Consistent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEffectOpRegistryConsistentTest::RunTest(const FString& Parameters)
{
    using namespace LDEffectOpRegistryDetail;
    using EOp = ELDDemoEffectOp;
    TArray<EOp> Ops;
    for (const TPair<FString, uint32>& Known : Parse(TEXT("Known")))
    {
        const LDEffectOps::FFacts* Facts = LDEffectOps::Find(Known.Key);
        if (TestTrue(Known.Key + TEXT(" has a row"), Facts != nullptr)) { Ops.Add(Facts->Op); }
    }
    const auto Flag = [](uint16 Bit) { return [Bit](EOp Op) { return uint32((LDEffectOps::Of(Op).Flags & Bit) != 0); }; };
    struct FFlag { const TCHAR* Fact; uint16 Bit; };
    for (const FFlag& Each : {FFlag{TEXT("Payload"), LDEffectOps::Payload}, FFlag{TEXT("ZoneRow"), LDEffectOps::ZoneRow},
        FFlag{TEXT("CardOnly"), LDEffectOps::CardOnly}, FFlag{TEXT("CardToo"), LDEffectOps::CardToo},
        FFlag{TEXT("BuildPayload"), LDEffectOps::BuildPayload}, FFlag{TEXT("BuildModifier"), LDEffectOps::BuildModifier},
        FFlag{TEXT("Body"), LDEffectOps::Body}})
    {
        Compare(*this, Each.Fact, TEXT("registry"), Ops, Parse(Each.Fact), Flag(Each.Bit));
    }
    Compare(*this, TEXT("Payload"), TEXT("IsPayloadOp"), Ops, Parse(TEXT("Payload")), [](EOp Op) { return uint32(LDSkillCraft::IsPayloadOp(Op)); });
    Compare(*this, TEXT("ZoneRow"), TEXT("IsZoneOp"), Ops, Parse(TEXT("ZoneRow")), [](EOp Op) { return uint32(LDSkillCraft::IsZoneOp(Op)); });

    struct FMode { const TCHAR* Fact; ELDDemoTargetMode Mode; };
    for (const FMode& Each : {FMode{TEXT("DeliversSelf"), ELDDemoTargetMode::Self}, FMode{TEXT("DeliversUnit"), ELDDemoTargetMode::Unit},
        FMode{TEXT("DeliversDirectionProjectile"), ELDDemoTargetMode::DirectionProjectile},
        FMode{TEXT("DeliversGroundPoint"), ELDDemoTargetMode::GroundPoint}})
    {
        const ELDDemoTargetMode Mode = Each.Mode;
        Compare(*this, Each.Fact, TEXT("Delivers"), Ops, Parse(Each.Fact), [Mode](EOp Op) { return uint32(LDSkillCraft::Delivers(Mode, Op)); });
    }
    for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::DirectionDash, ELDDemoTargetMode::DirectionCone, ELDDemoTargetMode::DirectionLine})
    {
        Compare(*this, TEXT("DeliversNothing"), TEXT("Delivers"), Ops, {}, [Mode](EOp Op) { return uint32(LDSkillCraft::Delivers(Mode, Op)); });
    }

    const auto Host = [](ELDSkillHost Bit) { return [Bit](EOp Op)
        { const FLDDemoEffectDefinition Effect = Row(Op); return uint32((LDSkillCraft::HostShape({Effect}) & uint8(Bit)) != 0); }; };
    Compare(*this, TEXT("SelfMove"), TEXT("HostShape"), Ops, Parse(TEXT("SelfMove")), Host(ELDSkillHost::SelfMove));
    Compare(*this, TEXT("Ram"), TEXT("HostShape"), Ops, Parse(TEXT("Ram")), Host(ELDSkillHost::Ram));
    // A host has an area exactly where its op's area fields are.
    Compare(*this, TEXT("Area"), TEXT("HostShape"), Ops, Parse(TEXT("Area"), FieldKinds, true),
        [](EOp Op) { const FLDDemoEffectDefinition Effect = Row(Op); return (LDSkillCraft::HostShape({Effect}) & uint8(ELDSkillHost::Area)) != 0
            ? FieldCode(LDQuantity::EffectFields(Op, ELDQty::Area)) : 0u; });

    const TMap<FString, uint32> Carriers = Parse(TEXT("Carriers"), CarrierNames);
    Compare(*this, TEXT("Carriers"), TEXT("Carriers"), Ops, Carriers,
        [](EOp Op) { const FLDDemoEffectDefinition Effect = Row(Op); return uint32(LDSkillCraft::Carriers(ELDDemoTargetMode::Self, {Effect})); });
    Compare(*this, TEXT("CarriedBy"), TEXT("CarriedBy"), Ops, Parse(TEXT("CarriedBy"), CarrierNames),
        [](EOp Op) { return uint32(LDSkillCraft::CarriedBy(Row(Op))); });

    // Clauses on a self skill: the op's own terms, an anchor with a push or pull, flies with a carrier.
    const TMap<FString, uint32> Clauses = Parse(TEXT("Clauses"), ClauseNames);
    TMap<FString, uint32> Provided;
    for (const EOp Op : Ops)
    {
        const FString Name = LDEffectOps::Of(Op).Name;
        uint32 Bits = Clauses.FindRef(Name);
        if (Bits & (1u << uint8(ELDSkillClause::Displace))) { Bits |= 1u << uint8(ELDSkillClause::Anchor); }
        if (Carriers.FindRef(Name) != 0) { Bits |= 1u << uint8(ELDSkillClause::Flies); }
        if (Bits != 0) { Provided.Add(Name, Bits); }
    }
    Compare(*this, TEXT("Clauses"), TEXT("Clauses"), Ops, Provided,
        [](EOp Op) { const FLDDemoEffectDefinition Effect = Row(Op); return uint32(LDSkillCraft::Clauses(ELDDemoTargetMode::Self, {Effect})); });
    // A 非攻击 skill zeroes the direct damage: the ops that give the damage term.
    TMap<FString, uint32> Direct;
    for (const TPair<FString, uint32>& Each : Clauses) { if (Each.Value & (1u << uint8(ELDSkillClause::Damage))) { Direct.Add(Each.Key, 1); } }
    Compare(*this, TEXT("DirectDamage"), TEXT("ApplyNonAttack"), Ops, Direct, [](EOp Op)
    {
        FLDDemoNonAttackParameters Parameters;
        Parameters.CostBp = 10000;
        FLDDemoAbilityValues Values;
        Values.Effects.Add(Row(Op));
        Values.Effects[0].BaseP2 = 100;
        LDSkillCraft::ApplyNonAttack(Parameters, Values);
        return uint32(Values.Effects[0].BaseP2 == 0);
    });

    Compare(*this, TEXT("Reach"), TEXT("EffectFields"), Ops, Parse(TEXT("Reach"), FieldKinds, true),
        [](EOp Op) { return FieldCode(LDQuantity::EffectFields(Op, ELDQty::Reach)); });
    Compare(*this, TEXT("Area"), TEXT("EffectFields"), Ops, Parse(TEXT("Area"), FieldKinds, true),
        [](EOp Op) { return FieldCode(LDQuantity::EffectFields(Op, ELDQty::Area)); });
    TestTrue(TEXT("Every known op was checked"), Ops.Num() > 100);
    return true;
}

// The field rows (LDEffectOps::Fields): grouped by op in native id order, only for ops without CustomFields, one member of
// the row's kind each, keys distinct per op, bounds that admit a value.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEffectOpFieldRowsTest, "Lockdown.Rules.SkillArchitecture.EffectOpRegistry.FieldRows",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEffectOpFieldRowsTest::RunTest(const FString& Parameters)
{
    using LDEffectOps::EFieldKind;
    int32 Previous = 0, Rows = 0;
    for (const LDEffectOps::FFieldRow& Field : LDEffectOps::AllFields())
    {
        const LDEffectOps::FFacts& Facts = LDEffectOps::Of(Field.Op);
        const FString Name = FString::Printf(TEXT("%s.%s"), Facts.Name ? Facts.Name : TEXT("?"), Field.Key);
        TestTrue(Name + TEXT(": a registry op read from its rows"), Facts.Name != nullptr && (Facts.Flags & LDEffectOps::CustomFields) == 0);
        TestTrue(Name + TEXT(": rows grouped by op in native id order"), int32(Field.Op) >= Previous);
        Previous = int32(Field.Op);
        const bool bFixed = LDEffectOps::FixedUnit(Field.Unit) != nullptr, bRational = LDEffectOps::RationalUnit(Field.Unit) != nullptr;
        const bool bCount = Field.Unit == EFieldKind::Count, bFlag = Field.Unit == EFieldKind::Flag;
        TestTrue(Name + TEXT(": exactly the member of its kind"), (Field.Fixed != nullptr) == bFixed && (Field.Rational != nullptr) == bRational
            && (Field.Int != nullptr) == bCount && (Field.Bool != nullptr) == bFlag && int32(bFixed) + bRational + bCount + bFlag == 1);
        TestTrue(Name + TEXT(": bounds admit a value"), Field.Min >= 0 && Field.Min <= Field.Max && (!bCount || Field.Max < MAX_int32)
            && (Field.Unit != EFieldKind::PositiveSec || Field.Min >= 1) && (Field.Unit != EFieldKind::Sec || Field.Min == 0));
        int32 Same = 0;
        for (const LDEffectOps::FFieldRow& Other : LDEffectOps::Fields(Field.Op)) { Same += FCString::Strcmp(Other.Key, Field.Key) == 0; }
        TestEqual(Name + TEXT(": one row per key"), Same, 1);
        ++Rows;
    }
    int32 Viewed = 0;
    for (const LDEffectOps::FFacts& Facts : LDEffectOps::All())
    {
        for (const LDEffectOps::FFieldRow& Field : LDEffectOps::Fields(Facts.Op))
        {
            TestTrue(FString::Printf(TEXT("%s: Fields returns its own rows"), Facts.Name), Field.Op == Facts.Op);
            ++Viewed;
        }
    }
    TestEqual(TEXT("Fields(Op) covers every row once"), Viewed, Rows);
    TestTrue(TEXT("Most ops are read from rows"), Rows > 200);
    return true;
}

// Every row-read op round-trips: each field lands in its member; a required field absent, an extra field, a bound, a unit
// or a token of the wrong type is refused the way the importer always refused it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEffectOpFieldRoundTripTest, "Lockdown.Rules.SkillArchitecture.EffectOpRegistry.FieldRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEffectOpFieldRoundTripTest::RunTest(const FString& Parameters)
{
    using LDEffectOps::EFieldKind;
    using LDEffectOps::FFieldRow;
    // A sample inside the bounds, distinct per row index so a swapped member shows.
    const auto Sample = [](const FFieldRow& Field, int32 Index) { return FMath::Clamp<int64>(Field.Min + 1 + Index, Field.Min, Field.Max); };
    const auto Token = [&Sample](const FFieldRow& Field, int32 Index) -> FString
    {
        if (const TCHAR* Unit = LDEffectOps::FixedUnit(Field.Unit))
        {
            return FString::Printf(TEXT("{\"unit\": \"%s\", \"%s\": %lld}"), Unit, LDEffectOps::FixedStorage(Field.Unit), Sample(Field, Index));
        }
        if (const TCHAR* Unit = LDEffectOps::RationalUnit(Field.Unit))
        {
            return FString::Printf(TEXT("{\"unit\": \"%s\", \"numerator\": %d, \"denominator\": 1}"), Unit, Index + 1);
        }
        return Field.Unit == EFieldKind::Count ? FString::Printf(TEXT("%lld"), Sample(Field, Index)) : FString(TEXT("true"));
    };
    // Reads Object (key -> token) for Op; Error holds the refusal.
    const auto Read = [](ELDDemoEffectOp Op, const TArray<TPair<FString, FString>>& Object, FLDDemoEffectDefinition& Out, FString& Error)
    {
        FString Text = TEXT("{");
        for (const TPair<FString, FString>& Pair : Object)
        {
            Text += FString::Printf(TEXT("%s\"%s\": %s"), Text.Len() > 1 ? TEXT(", ") : TEXT(""), *Pair.Key, *Pair.Value);
        }
        Text += TEXT("}");
        FTCHARToUTF8 Utf8(*Text);
        const TArray<uint8> Bytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
        Error.Reset();
        LDDemoContent::FCheck Check(Error);
        LDDemoContent::FValue Value;
        if (!LDDemoContent::Parse(Bytes, Value, Check, TEXT("effect"), false)) { return false; }
        LDDemoContent::FFields Fields(Check, Value, TEXT("effect"));
        return LDDemoContent::EffectFields(Fields, Op, Out) && Fields.Done();
    };
    int32 Ops = 0;
    for (const LDEffectOps::FFacts& Facts : LDEffectOps::All())
    {
        const TConstArrayView<FFieldRow> Rows = LDEffectOps::Fields(Facts.Op);
        if (Rows.IsEmpty()) { continue; }
        ++Ops;
        TArray<TPair<FString, FString>> Full;
        for (int32 Index = 0; Index < Rows.Num(); ++Index) { Full.Add({Rows[Index].Key, Token(Rows[Index], Index)}); }
        FLDDemoEffectDefinition Out;
        FString Error;
        if (!TestTrue(FString::Printf(TEXT("%s reads every field: %s"), Facts.Name, *Error), Read(Facts.Op, Full, Out, Error))) { continue; }
        for (int32 Index = 0; Index < Rows.Num(); ++Index)
        {
            const FFieldRow& Field = Rows[Index];
            const FString Name = FString::Printf(TEXT("%s.%s"), Facts.Name, Field.Key);
            if (Field.Fixed) { TestEqual(Name + TEXT(" lands in its member"), Out.*Field.Fixed, Sample(Field, Index)); }
            if (Field.Rational) { TestTrue(Name + TEXT(" lands in its member"), (Out.*Field.Rational).Numerator == Index + 1 && (Out.*Field.Rational).Denominator == 1); }
            if (Field.Int) { TestEqual(Name + TEXT(" lands in its member"), int64(Out.*Field.Int), Sample(Field, Index)); }
            if (Field.Bool) { TestTrue(Name + TEXT(" lands in its member"), Out.*Field.Bool); }

            TArray<TPair<FString, FString>> Without = Full;
            Without.RemoveAt(Index);
            FLDDemoEffectDefinition Absent;
            const bool bRead = Read(Facts.Op, Without, Absent, Error);
            if (Field.bOptional)
            {
                TestTrue(Name + TEXT(" may be absent and leaves its default"), bRead && (!Field.Fixed || Absent.*Field.Fixed == 0)
                    && (!Field.Rational || (Absent.*Field.Rational).Numerator == 0) && (!Field.Int || Absent.*Field.Int == 0)
                    && (!Field.Bool || !(Absent.*Field.Bool)));
            }
            else
            {
                TestTrue(FString::Printf(TEXT("%s is required: %s"), *Name, *Error), !bRead && Error.Contains(Field.Key));
            }
            const auto Refused = [&](const FString& Replacement, const TCHAR* Reason)
            {
                TArray<TPair<FString, FString>> Changed = Full;
                Changed[Index].Value = Replacement;
                FLDDemoEffectDefinition Ignored;
                const bool bAccepted = Read(Facts.Op, Changed, Ignored, Error);
                TestTrue(FString::Printf(TEXT("%s refuses %s: %s"), *Name, *Replacement, *Error), !bAccepted && Error.Contains(Reason));
            };
            if (const TCHAR* Unit = LDEffectOps::FixedUnit(Field.Unit))
            {
                const TCHAR* Storage = LDEffectOps::FixedStorage(Field.Unit);
                if (Field.Min > 0) { Refused(FString::Printf(TEXT("{\"unit\": \"%s\", \"%s\": %lld}"), Unit, Storage, Field.Min - 1), TEXT("integer outside")); }
                if (Field.Max < MAX_int64) { Refused(FString::Printf(TEXT("{\"unit\": \"%s\", \"%s\": %lld}"), Unit, Storage, Field.Max + 1), TEXT("integer outside")); }
                Refused(FString::Printf(TEXT("{\"unit\": \"bogus\", \"%s\": %lld}"), Storage, Sample(Field, Index)), TEXT("unsupported constant"));
            }
            else if (const TCHAR* RationalUnit = LDEffectOps::RationalUnit(Field.Unit))
            {
                Refused(FString::Printf(TEXT("{\"unit\": \"%s\", \"numerator\": 0, \"denominator\": 1}"), RationalUnit), TEXT("integer outside"));
            }
            else if (Field.Unit == EFieldKind::Count)
            {
                if (Field.Min > 0) { Refused(FString::Printf(TEXT("%lld"), Field.Min - 1), TEXT("integer outside")); }
                Refused(FString::Printf(TEXT("%lld"), Field.Max + 1), TEXT("integer outside"));
            }
            else
            {
                Refused(TEXT("1"), TEXT("expected boolean"));
            }
        }
        TArray<TPair<FString, FString>> Extra = Full;
        Extra.Add({TEXT("unexpected"), TEXT("1")});
        FLDDemoEffectDefinition Ignored;
        TestTrue(FString::Printf(TEXT("%s refuses an unknown field: %s"), Facts.Name, *Error),
            !Read(Facts.Op, Extra, Ignored, Error) && Error.Contains(TEXT("unknown field")));
    }
    TestTrue(TEXT("Every op with field rows round-tripped"), Ops > 100);
    return true;
}

#endif
