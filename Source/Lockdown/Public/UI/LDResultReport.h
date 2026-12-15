#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDHUDModel.h"
#include "LDResultReport.generated.h"

struct FLDDemoContentDefinitions;
class FLDDemoContentSnapshot;
struct FLDDamageSummaryView;
class UTexture2D;

// The match's result page (积分榜, approved candidate B): a header with FINAL, the verdict and the own standing; one standings
// table of every seat in the match's own order (delivered emblems, then completed sprays; the champion's row gold, the own row
// framed orange) with delivered emblems, completed sprays, damage to players, damage taken and K/D/A; under it where the own
// damage came from beside the picked seat's (left) and the own build beside the picked seat's (right): the winner by
// default, a click on any table row picks another. The footer strip is left to the HUD's actions (leaving, 构筑蓝图,
// votes, 再来一局). Painted at one fixed 1920 x 1080 design layout scaled to the widget, so it never re-lays out and never
// scrolls. Before the page, the winner moment (App Spec §7) paints only its banner over the world. Reads the frozen public
// result, the damage summary of that result and the display catalog only.
UCLASS()
class LOCKDOWN_API ULDResultReport : public UUserWidget
{
    GENERATED_BODY()
public:
    // Rebuilds the page's model when the result, the own seat, the summary or the catalog changed; otherwise nothing.
    // Snapshot (optional) gives each seat's base and level attributes, so the hover cards read bonus terms exactly.
    void Present(const FLDResultView& Result,const FGuid& Self,const FLDDamageSummaryView& Summary,const FLDDemoContentDefinitions* Content,
        const FLDDemoContentSnapshot* Snapshot=nullptr,TConstArrayView<LDHUD::FEventLine> RecentEmblems={});
    // The seat whose build and damage stand beside the own ones (a result row's contender); unknown ids are ignored.
    void Compare(const FGuid& Contender);
    const FGuid& Compared() const {return CompareWith;}
    // The damage sources the page lists for a seat (tests read them): names and percents, largest first; false when the
    // seat has no statistic.
    bool SourcesOf(const FGuid& Contender,TArray<FString>& OutNames,TArray<FString>& OutPercents,TArray<float>* OutWidths=nullptr) const;
    // Fades the page in from the result's arrival (seconds since); <0 shows it whole.
    void SetAge(float Age){Reveal=Age;}
    // The winner moment's banner instead of the page, Age seconds into it (<0: the page).
    void SetMoment(float Age);
    bool IsShowingMoment() const {return MomentAge>=0.f;}
    // The banner's lines for a result (tests read them): the title, the champion's name (empty without one) and the reason:
    // the winning delivery's number (交了第N枚徽章), or the timeout criterion that decided (score, earlier score, sprays).
    static void MomentLines(const FLDResultView& Result,FString& OutTitle,FString& OutName,FString& OutReason);
    // The page header's verdict before the gold 淫人王 (bCrowned) for a result and its champion's name.
    static FString VerdictOf(const FLDResultView& Result,const FString& WinnerName,bool& bOutCrowned);
    // The design-space table rows the comparison picks from (probes press them through the real hit test).
    int32 ComparePlateCount() const {return PickRects.Num();}
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
private:
    // A skill, card or final mod drawn as a tile: its icon and what the hover card reads it from.
    enum class EItem : uint8 { None, Card, Active };
    struct FItem{FString IconId;FName Id;EItem Kind=EItem::None;uint8 Level=1;int32 Seat=INDEX_NONE;};
    static constexpr float SourceTrack=250.f-44.f-58.f;
    struct FSource{FString IconId,Glyph,Name,Percent;float Width=0.f;};
    struct FSeat
    {
        FGuid Id;
        int32 Seat=0;
        FString Name;
        bool bWinner=false,bSelf=false,bLeft=false;
        double Damage=0.,Taken=0.;
        int64 Kills=0,Deaths=0,Assists=0;
        // Completed sprays on the final turf (the last timeout criterion).
        int64 Sprays=0;
        uint8 Level=0;
        bool bCombat=false,bBuild=false;
        // The build: per host (Q, W, E, D, 本体) the learned active (W/E/Q only) and the installed cards' icon ids.
        FItem HostActive[5];
        TArray<FItem> HostCards[5];
        // Turf Rush: emblems delivered.
        int32 TurfScore=0;
        TArray<int32> Points;
        // The seat's final attributes from the result (its frozen projection), for the hover cards' numbers.
        LDHUD::FCardStats Stats;
        bool bStats=false;
        // Where the seat's damage came from (its largest sources); bSources false when no statistic arrived for it.
        bool bSources=false;
        TArray<FSource> Sources;
    };
    TArray<FSeat> Seats;
    // Seat indices in the match's own order: the champion, then delivered emblems, then completed sprays (LDHUD::StandsBefore).
    TArray<int32> Order;
    // The place of each row of Order (ties share one, LDHUD::StandingPlaces).
    TArray<int32> Places;
    // The emblems that win (TURF.WinScore): the table's diamonds; none drawn without content.
    int32 WinScore=0;
    int32 Self=INDEX_NONE;
    FGuid CompareWith;
    bool bComparePage=false;
    TArray<LDHUD::FEventLine> EmblemHistory;
    int32 SelectedEvent=INDEX_NONE;
    FString ChampionArt;
    FString Verdict,Duration;
    bool bCrowned=false;
    // The frozen result the page was built from (the winner moment reads it).
    FLDResultView ShownView;
    float MomentAge=-1.f;
    FString MomentTitle,MomentName,MomentReason;
    int32 WinnerSeat=INDEX_NONE;
    TArray<FString> StatNames;
    // The points that open milestone tiers 1-3.
    int32 TierPoints[3]={};
    float Reveal=-1.f;
    // What the model was built from.
    FGuid ShownResult;uint64 ShownSerial=0;FGuid ShownSelf;uint64 ShownSummary=0;const void* ShownContent=nullptr;
    // The table's rows as painted (design space), for the click.
    mutable TArray<TPair<FBox2D,FGuid>> PickRects;
    // The tiles as painted (design space) and the one under the pointer (its hover card is painted over the page).
    mutable TArray<TPair<FBox2D,FItem>> ItemRects;
    FVector2D Pointer=FVector2D(-1.,-1.);
    const FLDDemoContentDefinitions* Catalog=nullptr;
    mutable FVector2D Origin=FVector2D::ZeroVector;
    mutable float Scale=1.f;
    // Textures by icon id or seat (held so the brushes stay valid).
    UPROPERTY() TMap<FString,TObjectPtr<UTexture2D>> Textures;
    TMap<FString,TSharedPtr<FSlateBrush>> Brushes;
    const FSlateBrush* Brush(const FString& Key,const FString& Asset);
    const FSeat* SeatOf(const FGuid& Id) const;
};
