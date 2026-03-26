#include "../stdafx.h"
#include "../PS3/XboxGameMode.h"
#include "../Common/Tutorial/Tutorial.h"

XboxGameMode::XboxGameMode(int iPad, Minecraft *minecraft, ClientConnection *connection)
	: TutorialMode(iPad, minecraft, connection)
{
	tutorial = new Tutorial(iPad);
}