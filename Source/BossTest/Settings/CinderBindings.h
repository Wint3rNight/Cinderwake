// The player's bindings: for each action, two keyboard or mouse keys and one gamepad button. Plain C++, so the rules
// (the defaults, what each slot can hold, the swap when a key is already taken) are unit tested. The fight's mapping
// context is built from it (Player/CinderInputActions.h) and the settings save it (Settings/CinderSettings.h).
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

enum class ECinderAction : uint8
{
	MoveForward,
	MoveBack,
	MoveLeft,
	MoveRight,
	Light,
	Heavy,
	Guard,
	Dodge,
	Sprint,
	Heal,
	LockOn,
	Count
};

// Key and AltKey take keyboard keys and mouse buttons; Pad takes a gamepad button.
enum class EBindSlot : uint8
{
	Key,
	AltKey,
	Pad,
	Count
};

struct FCinderBindings
{
	static constexpr int32 NumActions = static_cast<int32>(ECinderAction::Count);
	static constexpr int32 NumSlots = static_cast<int32>(EBindSlot::Count);

	static FCinderBindings Defaults();

	const FKey& Get(ECinderAction Action, EBindSlot Slot) const;

	// Whether this slot can hold this key at all. Never Esc, the console key or Start (they open the pause menu and the
	// console), never the mouse wheel or a stick.
	static bool CanHold(EBindSlot Slot, const FKey& Key);

	// The move directions have no gamepad slot: the left stick moves.
	static bool HasPadSlot(ECinderAction Action);

	// Puts Key in this slot. If another slot of the same kind (keyboard or gamepad) holds it, that slot gets this slot's
	// old key, so the two swap. Returns false and changes nothing if the slot can't hold the key.
	bool Bind(ECinderAction Action, EBindSlot Slot, const FKey& Key);

	// Whether no key is in two slots of the same kind (a file edited by hand could break this).
	bool IsValid() const;

	bool operator==(const FCinderBindings& Other) const;

	// Stable names for the settings file: "Light", "MoveForward".
	static const TCHAR* ActionName(ECinderAction Action);
	static bool ActionFromName(const FString& Name, ECinderAction& OutAction);

	// One action as a line of text, "Light=LeftMouseButton,None,Gamepad_RightShoulder", and back. Reading skips keys a
	// slot can't hold and leaves those slots as they were.
	FString ToLine(ECinderAction Action) const;
	bool FromLine(const FString& Line);

private:
	FKey Keys[NumActions][NumSlots];
};

// Short names for keys and buttons, as the prompts and the Controls tab show them: "LMB", "Space", "RB". An empty slot
// shows "-".
FText CinderKeyLabel(const FKey& Key);

// The action's name on screen: "Light attack", "Move forward".
FText CinderActionLabel(ECinderAction Action);
