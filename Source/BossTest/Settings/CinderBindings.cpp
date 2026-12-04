#include "Settings/CinderBindings.h"

#include "GameFramework/InputSettings.h"

#define LOCTEXT_NAMESPACE "Cinderwake"

namespace
{
	const TCHAR* const CinderActionNames[] = {
		TEXT("MoveForward"), TEXT("MoveBack"), TEXT("MoveLeft"), TEXT("MoveRight"),
		TEXT("Light"), TEXT("Heavy"), TEXT("Guard"), TEXT("Dodge"), TEXT("Sprint"), TEXT("Heal"), TEXT("LockOn"),
	};
	static_assert(static_cast<int32>(UE_ARRAY_COUNT(CinderActionNames)) == FCinderBindings::NumActions, "one name per action");

	bool IsPadBindSlot(EBindSlot Slot)
	{
		return Slot == EBindSlot::Pad;
	}

	// The gamepad buttons a slot can hold: every button except Start (it pauses), never a stick's direction.
	bool IsBindablePadButton(const FKey& Key)
	{
		static const FKey Allowed[] = {
			EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top,
			EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder, EKeys::Gamepad_LeftTrigger, EKeys::Gamepad_RightTrigger,
			EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_RightThumbstick,
			EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right,
			EKeys::Gamepad_Special_Left,
		};
		for (const FKey& A : Allowed)
		{
			if (Key == A)
			{
				return true;
			}
		}
		return false;
	}

	bool IsBindableMouseButton(const FKey& Key)
	{
		return Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton || Key == EKeys::MiddleMouseButton
			|| Key == EKeys::ThumbMouseButton || Key == EKeys::ThumbMouseButton2;
	}

	bool IsConsoleBindKey(const FKey& Key)
	{
		if (Key == EKeys::Tilde)
		{
			return true;
		}
		const UInputSettings* Settings = GetDefault<UInputSettings>();
		return Settings && Settings->ConsoleKeys.Contains(Key);
	}

	// A plain keyboard key: digital, and not a mouse, gamepad, touch or gesture key.
	bool IsBindableKeyboardKey(const FKey& Key)
	{
		return Key.IsDigital() && !Key.IsMouseButton() && !Key.IsGamepadKey() && !Key.IsTouch() && !Key.IsGesture()
			&& !Key.IsAxis1D() && !Key.IsAxis2D() && !Key.IsAxis3D() && Key != EKeys::AnyKey;
	}
}

FCinderBindings FCinderBindings::Defaults()
{
	FCinderBindings B;
	auto Set = [&B](ECinderAction Action, const FKey& Key, const FKey& Alt, const FKey& Pad)
	{
		FKey* Row = B.Keys[static_cast<int32>(Action)];
		Row[static_cast<int32>(EBindSlot::Key)] = Key;
		Row[static_cast<int32>(EBindSlot::AltKey)] = Alt;
		Row[static_cast<int32>(EBindSlot::Pad)] = Pad;
	};
	const FKey None;
	Set(ECinderAction::MoveForward, EKeys::W, None, None);
	Set(ECinderAction::MoveBack, EKeys::S, None, None);
	Set(ECinderAction::MoveLeft, EKeys::A, None, None);
	Set(ECinderAction::MoveRight, EKeys::D, None, None);
	// The souls layout on a pad: attacks on the right shoulder and trigger, guard on the left shoulder.
	Set(ECinderAction::Light, EKeys::LeftMouseButton, None, EKeys::Gamepad_RightShoulder);
	Set(ECinderAction::Heavy, EKeys::RightMouseButton, EKeys::F, EKeys::Gamepad_RightTrigger);
	Set(ECinderAction::Guard, EKeys::Q, EKeys::ThumbMouseButton, EKeys::Gamepad_LeftShoulder);
	Set(ECinderAction::Dodge, EKeys::SpaceBar, None, EKeys::Gamepad_FaceButton_Right);
	Set(ECinderAction::Sprint, EKeys::LeftShift, None, EKeys::Gamepad_FaceButton_Bottom);
	Set(ECinderAction::Heal, EKeys::E, None, EKeys::Gamepad_FaceButton_Left);
	Set(ECinderAction::LockOn, EKeys::Tab, EKeys::MiddleMouseButton, EKeys::Gamepad_RightThumbstick);
	return B;
}

const FKey& FCinderBindings::Get(ECinderAction Action, EBindSlot Slot) const
{
	return Keys[static_cast<int32>(Action)][static_cast<int32>(Slot)];
}

bool FCinderBindings::CanHold(EBindSlot Slot, const FKey& Key)
{
	if (!Key.IsValid() || Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right || IsConsoleBindKey(Key))
	{
		return false;
	}
	if (IsPadBindSlot(Slot))
	{
		return IsBindablePadButton(Key);
	}
	return IsBindableMouseButton(Key) || IsBindableKeyboardKey(Key);
}

bool FCinderBindings::HasPadSlot(ECinderAction Action)
{
	return Action != ECinderAction::MoveForward && Action != ECinderAction::MoveBack
		&& Action != ECinderAction::MoveLeft && Action != ECinderAction::MoveRight;
}

bool FCinderBindings::Bind(ECinderAction Action, EBindSlot Slot, const FKey& Key)
{
	if (Action == ECinderAction::Count || Slot == EBindSlot::Count || !CanHold(Slot, Key)
		|| (IsPadBindSlot(Slot) && !HasPadSlot(Action)))
	{
		return false;
	}
	FKey& Target = Keys[static_cast<int32>(Action)][static_cast<int32>(Slot)];
	if (Target == Key)
	{
		return true;
	}
	// Keyboard keys and mouse buttons share the two key slots; gamepad buttons have the pad slot.
	for (int32 A = 0; A < NumActions; ++A)
	{
		for (int32 S = 0; S < NumSlots; ++S)
		{
			if (IsPadBindSlot(static_cast<EBindSlot>(S)) == IsPadBindSlot(Slot) && Keys[A][S] == Key)
			{
				Keys[A][S] = Target;
			}
		}
	}
	Target = Key;
	return true;
}

bool FCinderBindings::IsValid() const
{
	TSet<FKey> Seen;
	for (int32 A = 0; A < NumActions; ++A)
	{
		for (int32 S = 0; S < NumSlots; ++S)
		{
			const FKey& Key = Keys[A][S];
			if (!Key.IsValid())
			{
				continue;
			}
			bool bAlready = false;
			Seen.Add(Key, &bAlready);
			if (bAlready || !CanHold(static_cast<EBindSlot>(S), Key)
				|| (IsPadBindSlot(static_cast<EBindSlot>(S)) && !HasPadSlot(static_cast<ECinderAction>(A))))
			{
				return false;
			}
		}
	}
	return true;
}

bool FCinderBindings::operator==(const FCinderBindings& Other) const
{
	for (int32 A = 0; A < NumActions; ++A)
	{
		for (int32 S = 0; S < NumSlots; ++S)
		{
			if (Keys[A][S] != Other.Keys[A][S])
			{
				return false;
			}
		}
	}
	return true;
}

const TCHAR* FCinderBindings::ActionName(ECinderAction Action)
{
	const int32 Index = static_cast<int32>(Action);
	return Index >= 0 && Index < NumActions ? CinderActionNames[Index] : TEXT("");
}

bool FCinderBindings::ActionFromName(const FString& Name, ECinderAction& OutAction)
{
	for (int32 A = 0; A < NumActions; ++A)
	{
		if (Name == CinderActionNames[A])
		{
			OutAction = static_cast<ECinderAction>(A);
			return true;
		}
	}
	return false;
}

FString FCinderBindings::ToLine(ECinderAction Action) const
{
	const FKey* Row = Keys[static_cast<int32>(Action)];
	return FString::Printf(TEXT("%s=%s,%s,%s"), ActionName(Action), *Row[0].ToString(), *Row[1].ToString(), *Row[2].ToString());
}

bool FCinderBindings::FromLine(const FString& Line)
{
	FString Name, Rest;
	ECinderAction Action;
	if (!Line.Split(TEXT("="), &Name, &Rest) || !ActionFromName(Name.TrimStartAndEnd(), Action))
	{
		return false;
	}
	TArray<FString> Parts;
	Rest.ParseIntoArray(Parts, TEXT(","), false);
	if (Parts.Num() != NumSlots)
	{
		return false;
	}
	for (int32 S = 0; S < NumSlots; ++S)
	{
		const FKey Key(*Parts[S].TrimStartAndEnd());
		const bool bEmpty = !Key.IsValid();
		if (bEmpty || (CanHold(static_cast<EBindSlot>(S), Key) && (S != static_cast<int32>(EBindSlot::Pad) || HasPadSlot(Action))))
		{
			Keys[static_cast<int32>(Action)][S] = bEmpty ? FKey() : Key;
		}
	}
	return true;
}

FText CinderKeyLabel(const FKey& Key)
{
	if (!Key.IsValid())
	{
		return INVTEXT("-");
	}
	static const TMap<FKey, FText> Short = {
		{ EKeys::LeftMouseButton, LOCTEXT("LMB", "LMB") },
		{ EKeys::RightMouseButton, LOCTEXT("RMB", "RMB") },
		{ EKeys::MiddleMouseButton, LOCTEXT("MMB", "MMB") },
		{ EKeys::ThumbMouseButton, LOCTEXT("Mouse4", "Mouse 4") },
		{ EKeys::ThumbMouseButton2, LOCTEXT("Mouse5", "Mouse 5") },
		{ EKeys::SpaceBar, LOCTEXT("Space", "Space") },
		{ EKeys::LeftShift, LOCTEXT("LShift", "Left Shift") },
		{ EKeys::RightShift, LOCTEXT("RShift", "Right Shift") },
		{ EKeys::LeftControl, LOCTEXT("LCtrl", "Left Ctrl") },
		{ EKeys::RightControl, LOCTEXT("RCtrl", "Right Ctrl") },
		{ EKeys::LeftAlt, LOCTEXT("LAlt", "Left Alt") },
		{ EKeys::RightAlt, LOCTEXT("RAlt", "Right Alt") },
		{ EKeys::Escape, LOCTEXT("Esc", "Esc") },
		{ EKeys::Enter, LOCTEXT("Enter", "Enter") },
		{ EKeys::Gamepad_FaceButton_Bottom, LOCTEXT("PadA", "A") },
		{ EKeys::Gamepad_FaceButton_Right, LOCTEXT("PadB", "B") },
		{ EKeys::Gamepad_FaceButton_Left, LOCTEXT("PadX", "X") },
		{ EKeys::Gamepad_FaceButton_Top, LOCTEXT("PadY", "Y") },
		{ EKeys::Gamepad_LeftShoulder, LOCTEXT("PadLB", "LB") },
		{ EKeys::Gamepad_RightShoulder, LOCTEXT("PadRB", "RB") },
		{ EKeys::Gamepad_LeftTrigger, LOCTEXT("PadLT", "LT") },
		{ EKeys::Gamepad_RightTrigger, LOCTEXT("PadRT", "RT") },
		{ EKeys::Gamepad_LeftThumbstick, LOCTEXT("PadL3", "L3") },
		{ EKeys::Gamepad_RightThumbstick, LOCTEXT("PadR3", "R3") },
		{ EKeys::Gamepad_DPad_Up, LOCTEXT("PadUp", "D-pad Up") },
		{ EKeys::Gamepad_DPad_Down, LOCTEXT("PadDown", "D-pad Down") },
		{ EKeys::Gamepad_DPad_Left, LOCTEXT("PadLeft", "D-pad Left") },
		{ EKeys::Gamepad_DPad_Right, LOCTEXT("PadRight", "D-pad Right") },
		{ EKeys::Gamepad_Special_Left, LOCTEXT("PadView", "View") },
		{ EKeys::Gamepad_Special_Right, LOCTEXT("PadStart", "Start") },
	};
	if (const FText* Found = Short.Find(Key))
	{
		return *Found;
	}
	return Key.GetDisplayName(false);
}

FText CinderActionLabel(ECinderAction Action)
{
	switch (Action)
	{
	case ECinderAction::MoveForward: return LOCTEXT("ActForward", "Move forward");
	case ECinderAction::MoveBack: return LOCTEXT("ActBack", "Move back");
	case ECinderAction::MoveLeft: return LOCTEXT("ActLeft", "Move left");
	case ECinderAction::MoveRight: return LOCTEXT("ActRight", "Move right");
	case ECinderAction::Light: return LOCTEXT("ActLight", "Light attack");
	case ECinderAction::Heavy: return LOCTEXT("ActHeavy", "Heavy attack");
	case ECinderAction::Guard: return LOCTEXT("ActGuard", "Guard");
	case ECinderAction::Dodge: return LOCTEXT("ActDodge", "Dodge");
	case ECinderAction::Sprint: return LOCTEXT("ActSprint", "Sprint");
	case ECinderAction::Heal: return LOCTEXT("ActHeal", "Heal");
	case ECinderAction::LockOn: return LOCTEXT("ActLock", "Lock on");
	default: return FText::GetEmpty();
	}
}

#undef LOCTEXT_NAMESPACE
