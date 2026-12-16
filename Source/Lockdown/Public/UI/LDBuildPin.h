#pragma once
#include "CoreMinimal.h"

struct FLDBlueprintStructure;
struct FLDDemoContentDefinitions;

// Phase 4 P4-C Build Pin C1 (构筑路标): a purely local note of which slot each core card of a chosen build goes to. It is
// stored in the local settings only (ULDControlSettings, schema 31); the server never learns it and no draw weight reads it.
// In a match it only adds the hover line PinHoverLine names and turns a plain pick of a pinned card to its slot when that slot
// takes the card (LDBuildRing::Build); the six frozen pages keep every box and button.
struct LOCKDOWN_API FLDBuildPinCard
{
    FName CardId;
    // 0..2 the Q/W/E server slot, 3 the dash, 4 the body (LDBuildPin::DashSlot / BodySlot).
    uint8 Slot = 0;
    bool operator==(const FLDBuildPinCard& Other) const { return CardId == Other.CardId && Slot == Other.Slot; }
};

struct LOCKDOWN_API FLDBuildPin
{
    // Player-facing name (a template's or a blueprint file's) and where it came from ("template:<stat id>" or
    // "blueprint:<file name>"); both empty when nothing is pinned.
    FString Name;
    FString Source;
    TArray<FLDBuildPinCard> Cards;
    bool IsSet() const { return !Cards.IsEmpty(); }
    // The pinned place of Card (each card id at most once); null when the pin does not name it.
    const FLDBuildPinCard* Find(FName Card) const;
    void Reset() { Name.Reset(); Source.Reset(); Cards.Reset(); }
    bool operator==(const FLDBuildPin& Other) const { return Name == Other.Name && Source == Other.Source && Cards == Other.Cards; }
    bool operator!=(const FLDBuildPin& Other) const { return !(*this == Other); }
};

namespace LDBuildPin
{
    constexpr uint8 DashSlot = 3;
    constexpr uint8 BodySlot = 4;
    // Storage bounds of the local file, not gameplay terms.
    constexpr int32 MaxCards = 16;
    constexpr int32 MaxTextChars = 64;
    // The stored shape: every card id a plain identifier of at most MaxTextChars, each once, each slot 0..BodySlot, at most
    // MaxCards; name and source at most MaxTextChars, both empty exactly when there are no cards.
    LOCKDOWN_API bool Validate(const FLDBuildPin& Pin, FString& Error);

    // One built-in five-stat street template: its stat, its flavour name and its core cards with their slots (approved card
    // ids and the approved recipes they complete in content.json; see docs/systems/VISION_AND_UI.md).
    struct FTemplateCard
    {
        const TCHAR* CardId;
        uint8 Slot;
    };
    struct FTemplate
    {
        const TCHAR* StatId;
        const TCHAR* Flavour;
        TConstArrayView<FTemplateCard> Cards;
    };
    LOCKDOWN_API TConstArrayView<FTemplate> StreetTemplates();
    // The pin of template Index ("体格 · 封街夜市" with the catalog's stat name): only the cards the catalog knows; false when the
    // index is out of range or none of its cards is in the catalog.
    LOCKDOWN_API bool FromTemplate(int32 Index, const FLDDemoContentDefinitions* Content, FLDBuildPin& Out);
    // The pin of a recorded build: every installed card once (its first row) on its recorded place: a skill card on the Q/W/E
    // slot whose active it sat on, a dash card on the dash, a body or basic card on the body. False when it names no card.
    LOCKDOWN_API bool FromStructure(const FLDBlueprintStructure& Build, const FString& Name, const FString& Source, FLDBuildPin& Out);
    // The ring host index of a pinned slot (LDHUD::EStorageColumn: Q/W/E 1..3, the dash 4, the body 0), INDEX_NONE otherwise.
    LOCKDOWN_API int32 HostOfSlot(uint8 Slot);
}
