#pragma once

#include "Fonts/SlateFontInfo.h"

// One set of metrics for Slate menus and the in-world Canvas.
namespace CalyxTypeface
{
	FSlateFontInfo Title(float Size);
	FSlateFontInfo Body(float Size, bool bBold = false);
}
