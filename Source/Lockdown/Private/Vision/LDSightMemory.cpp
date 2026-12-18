#include "Vision/LDSightMemory.h"

float LDSight::GhostAlpha(double AgeSeconds)
{
    return FMath::IsFinite(AgeSeconds) ? float(FMath::Clamp(1. - FMath::Max(AgeSeconds, 0.) / GhostSeconds, 0., 1.)) : 0.f;
}

void LDSight::FMemory::Observe(uint32 InMatch, uint32 InLife, double Now, TConstArrayView<FSample> Visible, TConstArrayView<FGuid> Died)
{
    if (InMatch == 0 || InLife == 0) { return; }
    if (InMatch != Match || InLife != Life)
    {
        Reset();
        Match = InMatch;
        Life = InLife;
    }
    LastFrameAt = Now;
    for (FSeen& Row : Rows)
    {
        Row.bVisible = false;
        Row.bDied |= Died.Contains(Row.Handle);
    }
    for (const FSample& Sample : Visible)
    {
        if (!Sample.Contender.IsValid()) { continue; }
        FSeen* Row = Rows.FindByPredicate([&Sample](const FSeen& Each) { return Each.Contender == Sample.Contender; });
        if (!Row)
        {
            Row = &Rows.AddDefaulted_GetRef();
            Row->Contender = Sample.Contender;
        }
        Row->Handle = Sample.Handle;
        Row->AtCm = Sample.AtCm;
        Row->SeenAt = Now;
        Row->bVisible = true;
        Row->bDied = false;
    }
}

const LDSight::FSeen* LDSight::FMemory::Find(const FGuid& Contender) const
{
    return Rows.FindByPredicate([&Contender](const FSeen& Each) { return Each.Contender == Contender; });
}

void LDSight::FMemory::Ghosts(double Now, TArray<FSeen>& Out) const
{
    Out.Reset();
    for (const FSeen& Row : Rows)
    {
        if (!Row.bVisible && !Row.bDied && GhostAlpha(Now - Row.SeenAt) > 0.f) { Out.Add(Row); }
    }
}

const LDSight::FSeen* LDSight::FMemory::VisibleAtEnd(uint32 InMatch, uint32 InLife, const FGuid& Contender, double Now, double WithinSeconds) const
{
    if (Match == 0 || InMatch != Match || InLife != Life || LastFrameAt < 0. || Now - LastFrameAt > WithinSeconds) { return nullptr; }
    const FSeen* Row = Find(Contender);
    return Row && Row->bVisible ? Row : nullptr;
}
