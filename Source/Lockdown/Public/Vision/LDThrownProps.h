#pragma once
#include "CoreMinimal.h"
#include "Vision/LDViewTypes.h"

// Phase 5A thrown props: the art catalog prop (FLDArtResolved::FindProp) a thrown flight draws as its body, by its look and
// the main element it carries (LDObservation::MainElementOf). Presentation only: which flights a viewer sees is vision's
// (SC-06), never this table's. Every prop is centred on its origin, +X forward along the flight, at its own catalog size.
namespace LDThrownProps
{
    inline constexpr const TCHAR* Chalk = TEXT("p5a_thrown_chalk");
    inline constexpr const TCHAR* Sock = TEXT("p5a_thrown_sock");
    inline constexpr const TCHAR* Thermos = TEXT("p5a_thrown_thermos");
    inline constexpr const TCHAR* Boba = TEXT("p5a_thrown_boba");
    inline constexpr const TCHAR* Stool = TEXT("p5a_thrown_stool");

    // A sock (and its return) is always the sock; a chalk throw (and its return) is the sock when it rots, the thermos
    // when it burns, the boba cup when it wets or chills, the stool when it shocks, and the chalk otherwise. Null for every
    // other look: areas, warnings, creations, the fist wind's front and the directional skill flight draw no thrown body.
    inline const TCHAR* PropOf(ELDObservedProjectileLook Look, uint8 Elements)
    {
        using ELook = ELDObservedProjectileLook;
        if (Look == ELook::Sock || Look == ELook::SockReturn) { return Sock; }
        if (Look != ELook::Chalk && Look != ELook::ChalkReturn) { return nullptr; }
        switch (static_cast<ELDDemoElement>(LDObservation::MainElementOf(Elements)))
        {
        case ELDDemoElement::Fire: return Thermos;
        case ELDDemoElement::Water:
        case ELDDemoElement::Chill: return Boba;
        case ELDDemoElement::Electric: return Stool;
        case ELDDemoElement::Rot: return Sock;
        default: return Chalk;
        }
    }
}
