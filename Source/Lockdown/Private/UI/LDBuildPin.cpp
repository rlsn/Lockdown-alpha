#include "UI/LDBuildPin.h"
#include "Development/LDBuildBlueprint.h"
#include "Development/LDDemoContentDefinitions.h"
#include "UI/LDHUDModel.h"

namespace
{
using FPinTemplateCard = LDBuildPin::FTemplateCard;
// The five street templates, one per stat in design order: two approved recipes on Q and W (or one recipe and a second core)
// plus the stat's own body card. Slots are suggestions only: a plain pick follows them when the slot takes the card now.
constexpr FPinTemplateCard PinPhysique[] = {
    {TEXT("build_rot"), 0}, {TEXT("build_tonnage"), 0},           // recipe_rotten_fist
    {TEXT("build_wall"), 1}, {TEXT("build_shove_through"), 1},    // recipe_night_market
    {TEXT("card_hulking_presence"), LDBuildPin::BodySlot}};
constexpr FPinTemplateCard PinThickSkin[] = {
    {TEXT("build_leash"), 0}, {TEXT("build_guard"), 0},           // recipe_shakedown
    {TEXT("build_escort"), 1}, {TEXT("build_stance"), 1},         // recipe_bulwark
    {TEXT("card_thick_hide"), LDBuildPin::BodySlot}};
constexpr FPinTemplateCard PinStrength[] = {
    {TEXT("build_hook"), 0}, {TEXT("build_heavy"), 0},            // recipe_harpoon
    {TEXT("card_third_breath"), LDBuildPin::BodySlot}, {TEXT("build_gouge"), LDBuildPin::BodySlot}};
constexpr FPinTemplateCard PinBrains[] = {
    {TEXT("build_soak"), 0}, {TEXT("build_spark"), 0},            // recipe_thunderstorm
    {TEXT("build_gravity"), 1}, {TEXT("build_ice"), 1},           // recipe_black_hole (fire)
    {TEXT("card_spellblade_echo"), LDBuildPin::BodySlot}};
constexpr FPinTemplateCard PinAgility[] = {
    {TEXT("build_swap"), 0}, {TEXT("build_vanish"), 0},           // recipe_switcheroo
    {TEXT("build_pump"), 1},                                      // recipe_fired_up (two copies)
    {TEXT("card_hands_first"), LDBuildPin::BodySlot}};

bool PinIdentifier(const FString& Text)
{
    if (Text.IsEmpty() || Text.Len() > LDBuildPin::MaxTextChars) { return false; }
    for (const TCHAR Char : Text)
    {
        if (!(FChar::IsAlnum(Char) || Char == TEXT('_'))) { return false; }
    }
    return true;
}
}

const FLDBuildPinCard* FLDBuildPin::Find(FName Card) const
{
    return Card.IsNone() ? nullptr : Cards.FindByPredicate([Card](const FLDBuildPinCard& Each) { return Each.CardId == Card; });
}

bool LDBuildPin::Validate(const FLDBuildPin& Pin, FString& Error)
{
    if (Pin.Cards.Num() > MaxCards || Pin.Name.Len() > MaxTextChars || Pin.Source.Len() > MaxTextChars
        || Pin.Name.Len() != FCString::Strlen(*Pin.Name) || Pin.Source.Len() != FCString::Strlen(*Pin.Source))
    { Error = TEXT("构筑路标的格式无效。"); return false; }
    if (Pin.Cards.IsEmpty() != (Pin.Name.IsEmpty() && Pin.Source.IsEmpty()) || (!Pin.Cards.IsEmpty() && (Pin.Name.IsEmpty() || Pin.Source.IsEmpty())))
    { Error = TEXT("构筑路标缺少名称、来源或卡牌。"); return false; }
    TSet<FName> Seen;
    for (const FLDBuildPinCard& Card : Pin.Cards)
    {
        bool bDuplicate = false;
        Seen.Add(Card.CardId, &bDuplicate);
        if (bDuplicate || Card.Slot > BodySlot || !PinIdentifier(Card.CardId.ToString()))
        { Error = TEXT("构筑路标的卡牌或槽位无效。"); return false; }
    }
    Error.Empty();
    return true;
}

TConstArrayView<LDBuildPin::FTemplate> LDBuildPin::StreetTemplates()
{
    static const FTemplate Templates[] = {
        {TEXT("stat_physique"), TEXT("封街夜市"), PinPhysique},
        {TEXT("stat_thick_skin"), TEXT("街头讹人"), PinThickSkin},
        {TEXT("stat_strength"), TEXT("鱼叉重拳"), PinStrength},
        {TEXT("stat_brains"), TEXT("雷暴黑洞"), PinBrains},
        {TEXT("stat_agility"), TEXT("调包快手"), PinAgility}};
    return Templates;
}

bool LDBuildPin::FromTemplate(int32 Index, const FLDDemoContentDefinitions* Content, FLDBuildPin& Out)
{
    const TConstArrayView<FTemplate> Templates = StreetTemplates();
    if (!Templates.IsValidIndex(Index)) { return false; }
    const FTemplate& Template = Templates[Index];
    FLDBuildPin Pin;
    Pin.Name = (Content ? LDHUD::ContentName(Content, Template.StatId) : FString(Template.StatId)) + TEXT(" · ") + Template.Flavour;
    Pin.Source = FString(TEXT("template:")) + Template.StatId;
    for (const FTemplateCard& Card : Template.Cards)
    {
        if (Content && !LDHUD::CardDefinitionOf(Content, FName(Card.CardId))) { continue; }
        if (!Pin.Find(FName(Card.CardId))) { Pin.Cards.Add({FName(Card.CardId), Card.Slot}); }
    }
    if (Pin.Cards.IsEmpty()) { return false; }
    Pin.Name = Pin.Name.Left(MaxTextChars);
    Out = MoveTemp(Pin);
    return true;
}

bool LDBuildPin::FromStructure(const FLDBlueprintStructure& Build, const FString& Name, const FString& Source, FLDBuildPin& Out)
{
    FLDBuildPin Pin;
    Pin.Name = Name.Left(MaxTextChars);
    Pin.Source = Source.Left(MaxTextChars);
    for (const FLDBlueprintCard& Row : Build.Cards)
    {
        const FName Card(*Row.Card);
        if (!PinIdentifier(Row.Card) || Pin.Find(Card) || Pin.Cards.Num() >= MaxCards) { continue; }
        uint8 Slot = BodySlot;
        if (Row.Target == TEXT("dash")) { Slot = DashSlot; }
        else if (Row.Target == TEXT("skill"))
        {
            const FLDBlueprintActive* Active = Build.Actives.FindByPredicate([&Row](const FLDBlueprintActive& Each) { return Each.Ability == Row.Host; });
            const int32 Key = !Active ? INDEX_NONE : Active->Slot == TEXT("Q") ? 0 : Active->Slot == TEXT("W") ? 1 : Active->Slot == TEXT("E") ? 2 : INDEX_NONE;
            if (Key == INDEX_NONE) { continue; }
            Slot = uint8(Key);
        }
        Pin.Cards.Add({Card, Slot});
    }
    if (Pin.Cards.IsEmpty() || Pin.Name.IsEmpty() || Pin.Source.IsEmpty()) { return false; }
    Out = MoveTemp(Pin);
    return true;
}

int32 LDBuildPin::HostOfSlot(uint8 Slot)
{
    if (Slot < DashSlot) { return int32(Slot) + 1; }
    if (Slot == DashSlot) { return int32(LDHUD::EStorageColumn::Dash); }
    if (Slot == BodySlot) { return int32(LDHUD::EStorageColumn::Body); }
    return INDEX_NONE;
}
