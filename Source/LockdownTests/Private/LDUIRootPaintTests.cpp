#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/HittestGrid.h"
#include "Rendering/ElementBatcher.h"
#include "Rendering/RenderingPolicy.h"
#include "Rendering/ShaderResourceManager.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/LDUIPaint.h"
#include "UI/LDUIRoot.h"
#include "UI/LDWidgets.h"
#include "Widgets/SWindow.h"

namespace
{
    class FNoResources final : public FSlateShaderResourceManager
    {
    public:
        virtual FSlateShaderResourceProxy* GetShaderResource(const FSlateBrush&,FVector2f,float) override{return nullptr;}
        virtual ISlateAtlasProvider* GetTextureAtlasProvider() override{return nullptr;}
    };
    class FBatchOnlyPolicy final : public FSlateRenderingPolicy
    {
    public:
        explicit FBatchOnlyPolicy(const TSharedRef<FSlateFontServices>& Fonts):FSlateRenderingPolicy(Fonts,0.f){}
        virtual TSharedRef<FSlateShaderResourceManager> GetResourceManager() const override{return Resources;}
        virtual bool IsVertexColorInLinearSpace() const override{return false;}
    private:
        TSharedRef<FSlateShaderResourceManager> Resources=MakeShared<FNoResources>();
    };
}

// The window's draw pass starts at the first batch of the lowest layer, even when Slate dropped that batch as empty (a
// whitespace-only text, a mesh without triangles); drawing it fails RenderBatch.NumIndices > 0 in the packaged game.
// The root paints under every widget of the match, so its first batch must always be drawable.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIRootFirstBatchTest,"Lockdown.Rules.UIRootFirstBatch",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIRootFirstBatchTest::RunTest(const FString& Parameters)
{
    if(!FSlateApplication::IsInitialized()||!FSlateApplication::Get().GetRenderer())
    {
        AddError(TEXT("The Slate application is required to batch the root's paint."));
        return false;
    }
    ULDUIRoot* Root=NewObject<ULDUIRoot>(GetTransientPackage());
    Root->WidgetTree=NewObject<UWidgetTree>(Root,NAME_None,RF_Transient);
    ULDPaintLayer* Layer=Root->WidgetTree->ConstructWidget<ULDPaintLayer>();
    Layer->Painter=[](const LDUIPaint::FContext& Paint)
    {
        const FSlateResourceHandle White=FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
        const FSlateRenderTransform& ToWindow=Paint.Geometry.GetAccumulatedRenderTransform();
        TArray<FSlateVertex> Verts;
        for(const FVector2f Corner:{FVector2f(0.f,0.f),FVector2f(40.f,0.f),FVector2f(0.f,40.f)})
        {Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow,Corner,FVector2f::ZeroVector,FColor::White));}
        // The lowest batch of the frame has vertices but nothing to draw.
        FSlateDrawElement::MakeCustomVerts(Paint.Elements,Paint.Layer,White,Verts,TArray<SlateIndex>(),nullptr,0,0);
        FSlateDrawElement::MakeCustomVerts(Paint.Elements,Paint.Layer+1,White,Verts,TArray<SlateIndex>({0,1,2}),nullptr,0,0);
    };
    Root->WidgetTree->RootWidget=Layer;
    const TSharedRef<SWidget> Slate=Root->TakeWidget();

    const TSharedRef<SWindow> Window=SNew(SWindow).ClientSize(FVector2f(80.f,80.f));
    FHittestGrid HitTest;
    FSlateWindowElementList Draw{TSharedPtr<SWindow>(Window)};
    Slate->Paint(FPaintArgs(nullptr,HitTest,FVector2D::ZeroVector,0.,0.f),FGeometry::MakeRoot(FVector2D(80,80),FSlateLayoutTransform()),
        FSlateRect(0,0,80,80),Draw,0,FWidgetStyle(),true);

    FSlateElementBatcher Batcher(MakeShared<FBatchOnlyPolicy>(FSlateApplication::Get().GetRenderer()->GetFontServices()));
    Batcher.AddElements(Draw);
    const FSlateBatchData& Batches=Draw.GetBatchData();
    const int32 First=Batches.GetFirstRenderBatchIndex();
    TestTrue(TEXT("The root's paint produces batches"),Batches.GetRenderBatches().IsValidIndex(First));
    if(Batches.GetRenderBatches().IsValidIndex(First))
    {
        TestTrue(TEXT("The window's draw pass starts at a drawable batch"),Batches.GetRenderBatches()[First].IsValidForRendering());
    }
    Root->ReleaseSlateResources(true);
    return true;
}
