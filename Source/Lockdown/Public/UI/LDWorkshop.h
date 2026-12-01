#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Development/LDGrowthProtocol.h"
#include "UI/LDBuildRingModel.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDHUDModel.h"
#include "LDWorkshop.generated.h"

class ULDChoicesPanel;
class ULDComponentStorage;
class ULDStatBar;
class UTexture2D;
struct FLDCombatOwnerView;
struct FLDDemoContentDefinitions;

// The build page (构筑页, APP_SPEC §7; the approved two-wing table, issue #406 B · 双翼表格, Artifacts/Audits/LowLoadUI).
// Open in a rest and in the death wait, it leaves the centre of the screen to the map and the own character. One board, no
// pages: the left wing is the skill table (Q, W, E and 本体 with their cards, 劲, cooldown and castability; a locked slot names
// the rest that opens it) over the five stat cells; the right wing stacks the banked card batches (each folds open on its own,
// with its own reroll and stash), the library and the rest shop (shown disabled in the death wait). When the wing is short the
// sections the player did not open last fold to their header line. A click on an option picks it and installs it on its
// suggested skill (the corner tag); a drag installs it elsewhere; a right click only collects it.
// The library lists its cards by group (元素牌, 构筑牌, 被动牌); a skill row shows its element cards, a rule, then its other
// build cards. A library card's mark selects it for the outlet in the library header: sell the marked cards, or trade three.
// Closed (the field), it draws only the stat chip beside the HUD band (unspent points with the ring key, and the banked
// batches' count), the "+N" that flies from the own character to the chip when points arrive and, while the ring key is
// held, the cursor-centric five-stat marking menu (anchored where the cursor stood on open, clamped inside the viewport:
// unspent points at the hub, five fixed stat sectors with minimalist keystone arcs, contextual gain callout on hover,
// instant pass-through on release); there is no build affordance on the field.
// Presentation only: a click is an intent sent through the existing command owners (the card storage for installs, the 构筑
// tray for offers, the shop and rest services, the stat bar for points); the server decides and every refusal reads as one
// line.
UCLASS()
class LOCKDOWN_API ULDWorkshop : public UUserWidget
{
    GENERATED_BODY()
public:
    enum class EMode : uint8 { Closed, Open };
    // The right wing's stacked sections. The one the player opened last stays open; the others fold to a header line when
    // the wing would overflow (nothing scrolls).
    enum class ESection : uint8 { Batches, Library, Shop };
    struct FInput
    {
        EMode Mode=EMode::Closed;
        // The gameplay HUD shows for the own match (the closed state draws only then).
        bool bShown=false;
        const FLDProgressionView* Progression=nullptr;
        uint32 Match=0;
        const FLDDemoContentDefinitions* Content=nullptr;
        const FLDCombatOwnerView* Combat=nullptr;
        LDProgression::EMatchStage Stage=LDProgression::EMatchStage::Closed;
        LDHUD::FCardStats Stats;
        LDHUD::FSlotKeys Keys;
        FString DashKey;
        // The ring key (held, the field's stat ring shows).
        FString StatKey;
        TArray<FLDCombatAttributeRowView> Attributes;
        // The rest's index (R0..R3) in a rest, else INDEX_NONE; the death wait.
        int32 RestIndex=INDEX_NONE;
        bool bDead=false;
        // The ring key is held: the field's stat ring shows.
        bool bStatRing=false;
        // The own character's place on the screen (viewport pixels; negative: unknown), where arriving points start.
        FVector2D OwnScreen=FVector2D(-1.,-1.);
        // The HUD band (absolute; empty when hidden): the field chip stands right of it, the stat rows above it.
        FSlateRect Band;
    };
    void Present(const FInput& Input,const FGeometry* HudGeometry=nullptr);
    bool IsOpen() const {return Mode==EMode::Open;}
    // The page is still fading in or dealing its batches (the HUD keeps presenting every frame meanwhile).
    bool IsOpening() const;
    // Over a part of the page that takes the pointer (world clicks elsewhere still move the character).
    bool IsHit(FVector2D Absolute) const;
    // Keys 1/2/3 pick an option of the first open batch (Alt: only collect it); true when the key was taken.
    bool HandleKey(const FKey& Key,bool bAlt);
    TWeakObjectPtr<ULDComponentStorage> Storage;
    TWeakObjectPtr<ULDStatBar> StatBar;
    TWeakObjectPtr<ULDChoicesPanel> Choices;
    // A local refusal line (the HUD's toast).
    TFunction<void(const FString&)> Notify;
    void ApplyTextScale(float Scale);
    void AllocationApplied(const FLDBuildReceipt& Receipt);
    // The pointer's parts. Host is a row (LDHUD::EStorageColumn) or a batch's place in the shown order; Index a card, option,
    // delivery, stat or shop item.
    enum class EHit : uint8 { None, Batch, Option, Reroll, Stash, Library, Hand, Row, Delivery, Installed, Stat, Respec, Shop,
        ShopRefresh, Chip, Mark, Sell, Trade, ShopHead };
    // Probes and tests: hover a part as if the pointer were over it (Kind None releases it), select a library card, open a
    // section and fold a batch open or shut.
    void PinHover(EHit Kind,int32 Host,int32 Index);
    // Probes: hold the stat ring open as if the ring key were held (false releases it); LocalOrigin >= 0 pins its local anchor.
    void PinRing(bool bHeld,FVector2D LocalOrigin=FVector2D(-1.,-1.)){bPinnedRing=bHeld;PinnedRingOrigin=bHeld?LocalOrigin:FVector2D(-1.,-1.);}
    // Probes (WITH_DEV_AUTOMATION_TESTS; nothing otherwise): the click a pointer press on that part makes.
    void ProbeClick(EHit Kind,int32 Host,int32 Index,bool bRight=false);
    bool SelectHand(int32 Index);
    void ShowSection(ESection Next);
    void ExpandBatch(int32 ShownIndex,bool bOpen);
    // Probes: show the drag of an option onto a row as it would be mid-drag (ShownIndex INDEX_NONE releases it).
    void PinDrag(int32 ShownIndex,int32 Option,int32 OverHost);
    const LDBuildRing::FView& View() const {return Ring;}
    // The current layout's faults: empty when every part is inside the screen, the wings keep the centre clear, no row
    // overlaps another, nothing reaches the HUD band and the hover card covers neither the hovered part nor its row (probes
    // and tests). The page never scrolls: what does not fit folds (the library first, then the batches' cards).
    TArray<FString> LayoutProblems() const;
    // The ground under the open page: side scrims (ink 72% at the edge, 50% at the wing's inner edge, clear by 720 design px)
    // and the bottom scrim, painted by the HUD's ULDWorkshopGround layer under every HUD surface.
    int32 PaintGround(const FGeometry& Geometry,FSlateWindowElementList& Elements,int32 Layer) const;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry,float DeltaSeconds) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
private:
    friend class FLDBuildPageLayoutTest;
    friend class FLDBuildPageIntentTest;
    friend class FLDHUDStatWheelTest;
    struct FHit
    {
        EHit Kind=EHit::None;
        int32 Host=INDEX_NONE;
        int32 Index=INDEX_NONE;
        bool operator==(const FHit& Other) const {return Kind==Other.Kind&&Host==Other.Host&&Index==Other.Index;}
        bool IsNone() const {return Kind==EHit::None;}
    };
    struct FBoxHit
    {
        FHit Hit;
        FBox2D Box;
    };
    // One frame's layout in local units, shared by the paint pass and the hit test.
    struct FLayout
    {
        float U=1.f;      // design px -> local units
        float F=1.f;      // text scale
        float K=1.f;      // local units -> pixels
        FVector2D Size=FVector2D(1920.,1080.);
        // The two wings' outer boxes and the header of each.
        FBox2D Left=FBox2D(ForceInit);
        FBox2D Right=FBox2D(ForceInit);
        // Each table row (by host), each batch plate (by shown place), the library's and the shop's header lines, the stat strip.
        TArray<FBox2D> Rows;
        TArray<FBox2D> Batches;
        FBox2D LibraryHead=FBox2D(ForceInit);
        FBox2D ShopHead=FBox2D(ForceInit);
        // The field chip, and the stat ring (RingOuter 0: not shown) around its centre.
        FBox2D Chip=FBox2D(ForceInit);
        FVector2D RingCentre=FVector2D::ZeroVector;
        float RingInner=0.f;
        float RingOuter=0.f;
        FBox2D RingCallout=FBox2D(ForceInit);
        // The rule between a skill row's element cards and its other cards; the library's group headings.
        TArray<FBox2D> Rules;
        struct FGroupHead
        {
            FBox2D Box;
            LDBuildRing::ECardGroup Group=LDBuildRing::ECardGroup::Body;
            int32 Count=0;
        };
        TArray<FGroupHead> Groups;
        // The hover card (empty while nothing is hovered).
        FBox2D Card=FBox2D(ForceInit);
        FBox2D Band=FBox2D(ForceInit);
        TArray<FBoxHit> Boxes;
    };
    EMode Mode=EMode::Closed;
    // The right wing's section the player opened last (it keeps its room when the wing is short).
    ESection OpenSection=ESection::Batches;
    FInput Latest;
    FLDProgressionView View0;
    LDBuildRing::FView Ring;
    LDHUD::FStorageView StorageView;
    FLayout Layout;
    FHit Hovered;
    FHit Pinned;
    bool bPinnedRing=false;
    FVector2D PinnedRingOrigin=FVector2D(-1.,-1.);
    // Cursor-centric marking menu state: anchored where the cursor stood on open, animated without blocking input.
    bool bRingLatched=false;
    FVector2D RingAnchorRaw=FVector2D(-1.,-1.);
    float RingOpenLinear=0.f;
    TArray<float> RingHover;
    TArray<float> RingShownPoints;
    TArray<double> RingConfirmAt;
    TArray<double> RingKeystoneAt;
    TArray<int32> RingAckBonus;
    uint64 RingAckRevision=0;
    uint32 RingStateMatch=0;
    uint8 RingKnownKeystones=0;
    bool bRingPointsSeeded=false;
    double RingHubConfirmAt=-1.;
    double LastRingHoverCueAt=-1.;
    int32 LastHoveredRingStat=INDEX_NONE;
    bool IsRingActive() const;
    bool IsRingAnimating() const;
    int32 ConfirmedStatPoints(int32 Stat) const;
    int32 RingAllocateStep(int32 Stat) const;
    struct FRingGainRow
    {
        FString Amount;
        FString Label;
    };
    struct FRingCallout
    {
        FString StatName;
        FString FromPoints;
        FString ToPoints;
        TArray<FRingGainRow> Gains;
        FString KeystoneHead;
        FString KeystoneRule;
        bool bKeystoneActive=false;
    };
    FRingCallout BuildRingCallout(int32 Stat) const;
    // The batches in the order shown: the queue's order, the stashed ones after it in the order they were stashed.
    TArray<int32> Shown;
    TArray<FGuid> Stashed;
    // A batch the player folded open or shut (the first shown is open by default).
    TMap<FGuid,bool> Folded;
    bool IsExpanded(int32 ShownIndex) const;
    // The library and the shop sections as the player left them, and as this frame shows them (folded when short of room).
    bool bLibraryOpen=true;
    bool bShopOpen=true;
    bool bLibraryShown=true;
    bool bShopShown=true;
    // The selected library card (its first copy's key).
    FName Selected;
    // The library copies marked for the outlet (copy keys; a row of copies marks one more per click).
    TArray<FName> Marked;
    // Points that arrived on the field, flying to the chip: the gain, when it left and from where (viewport pixels).
    struct FFly
    {
        int64 Gain=0;
        double At=0.;
        FVector2D From=FVector2D(-1.,-1.);
    };
    TArray<FFly> Flies;
    uint32 FlyMatch=0;
    int64 LastEarned=-1;
    // The stat wedge under a local point (INDEX_NONE: off the ring).
    int32 RingStatAt(FVector2D Local) const;
    // A left press on a card or an option: a click when released in place, a drag once the pointer moves 8 px; while
    // dragging the held thing is Selected (or the dragged option), so the rows that take it light up.
    FHit PressHit;
    FVector2D PressAt=FVector2D::ZeroVector;
    bool bPressing=false;
    bool bDragging=false;
    bool bDragFromRow=false;
    FHit DraggedOption;
    int32 PinnedOver=INDEX_NONE;
    void BeginDrag();
    void DropAt(const FHit& Target);
    // The rows a held card or option can go on (bit per host index), and the one it would go on by a click.
    uint8 HeldTargets(FName& OutDefinition) const;
    mutable FName FitMemoCard;
    mutable uint32 FitMemoModel=0;
    mutable uint8 FitMemoRows=0;
    // The delivery strip of each Q/W/E row (LDHUD::DeliveryPicker, memoized on ModelSerial), and the row whose strip is open.
    const LDHUD::FDeliveryPicker* PickerOf(int32 HostIndex) const;
    mutable TArray<LDHUD::FDeliveryPicker> Pickers;
    mutable uint32 PickerMemo=0;
    int32 PickerHost=INDEX_NONE;
    // The install preview of a card on a Q/W/E row (LDHUD::CraftPreview, memoized on the card and ModelSerial).
    const LDHUD::FCraftSlotPreview* PreviewOn(FName Card,int32 HostIndex) const;
    mutable FName PreviewMemoCard;
    mutable uint32 PreviewMemoModel=0;
    mutable LDHUD::FCraftPreview PreviewMemo;
    float TextScale=1.f;
    double OpenedAt=-1.;
    // The batches as last shown, for the deal.
    uint32 BatchKey=0;
    double BatchAt=-1.;
    bool bWantShown=false;
    bool bTakesPointer=false;
    void ApplyVisibility();
    // What the model was last built from; Rebuild builds again only when one of them differs. ModelSerial counts the builds.
    struct FModelKey
    {
        bool bBuilt=false;
        FLDProgressionView View;
        const FLDDemoContentDefinitions* Content=nullptr;
        TArray<FLDCombatAttributeRowView> Attributes;
        LDHUD::FCardStats Stats;
        LDHUD::FSlotKeys Keys;
        FString DashKey;
        TArray<int32> Points;
        int64 Unspent=0;
        int32 RestIndex=INDEX_NONE;
        bool bOwnStorage=false;
        TArray<FName> StoredCards;
        TBitArray<> StoredFresh;
    };
    FModelKey ModelKey;
    uint32 ModelSerial=0;
    // What an installed growth or conversion card does right now, from the owner's own combat view: a corner count
    // (INDEX_NONE: none) and a line for the hover card. False for a card whose live numbers the client is not sent.
    bool LiveOf(const LDBuildRing::FCard& Card,int32& Badge,FString& Line) const;
    double UiNow() const;
    float OpenAmount() const;
    void Rebuild();
    void ComputeLayout(const FGeometry& Geometry);
    void LayoutCard();
    FHit HitAt(FVector2D Local) const;
    void Click(const FHit& Hit,bool bRight);
    void Tell(const FString& Text) const;
    // The hit currently drawn as hovered (the pin, else the pointer).
    FHit Focus() const {return Pinned.IsNone()?Hovered:Pinned;}
    const LDBuildRing::FCard* SelectedCard() const;
    const LDBuildRing::FOption* OptionOf(const FHit& Hit) const;
    const LDBuildRing::FBatch* BatchOf(int32 ShownIndex) const;
    // The hover card for the focused part (empty name: none): the name and its kind, the gain and cost lines, the target and
    // the numbers it changes there.
    struct FInfo
    {
        FString Name,Kind,Body;
        TArray<FString> Gains,Costs;
        FString Target;
        FString Delta,Extra;
    };
    FInfo InfoOf(const FHit& Hit) const;
    // The row preview while an option or a library card is hovered, held or dragged: its row and the install preview there.
    struct FRowPreview
    {
        int32 Host=INDEX_NONE;
        FName Card;
        FString IconId,Name;
        ELDCardForm Form=ELDCardForm::Body;
        const LDHUD::FCraftSlotPreview* Slot=nullptr;
    };
    FRowPreview PreviewOf() const;
    // Painting.
    void PaintLeft(LDRingPaint::FPainter& P) const;
    void PaintBatches(LDRingPaint::FPainter& P) const;
    void PaintLibrary(LDRingPaint::FPainter& P) const;
    void PaintStats(LDRingPaint::FPainter& P) const;
    void PaintShop(LDRingPaint::FPainter& P) const;
    void PaintCard(LDRingPaint::FPainter& P) const;
    void PaintClosed(LDRingPaint::FPainter& P) const;
    void PaintStatCell(LDRingPaint::FPainter& P,const FBox2D& Cell,int32 Stat) const;
    void PaintRing(LDRingPaint::FPainter& P) const;
    void PaintFlies(LDRingPaint::FPainter& P) const;
    // A card face: its icon (or the name's first character), the element strip, the 2 px rule (3 px white when held or
    // hovered), the body card's cut corner and the suggested place's tag.
    enum class ETile : uint8 { Plain, Hot, Dim, Ghost };
    void PaintTile(LDRingPaint::FPainter& P,const FBox2D& Box,const FString& IconId,const FString& Name,ELDCardForm Form,
        FName Definition,ETile State,const FString& Tag=FString(),bool bBigTag=false) const;
};

// The ground layer of the open page: the HUD places it under its band, minimap and chrome, so the scrims never cover them.
UCLASS()
class LOCKDOWN_API ULDWorkshopGround : public UUserWidget
{
    GENERATED_BODY()
public:
    TWeakObjectPtr<ULDWorkshop> Page;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
};
