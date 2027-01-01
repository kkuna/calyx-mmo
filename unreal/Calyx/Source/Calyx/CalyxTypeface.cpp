#include "CalyxTypeface.h"

#include "Fonts/CompositeFont.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

namespace
{
TSharedPtr<const FCompositeFont> CalyxFamily()
{
	// Keep these objects alive across HUD frames and temporary Slate windows. The
	// engine's font measure and glyph caches use the composite font identity.
	static const TSharedPtr<const FCompositeFont> Family = []()
	{
		TSharedRef<FCompositeFont> Out = MakeShared<FCompositeFont>();
		const FString Root = FPaths::ProjectContentDir() / TEXT("Calyx/Type");
		auto Add = [&](const TCHAR* Key, const TCHAR* File)
		{
			Out->DefaultTypeface.Fonts.Emplace(FName(Key), Root / File, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		};
		Add(TEXT("Regular"), TEXT("FiraSans-Regular.ttf"));
		Add(TEXT("Bold"), TEXT("FiraSans-SemiBold.ttf"));
		Add(TEXT("Title"), TEXT("YsabeauSC-ExtraBold.ttf"));
		// Preserve Slate's Arabic and CJK support when replacing the main faces.
		// Names accepted by CalyxGear::CheckName may also use scripts the engine
		// only supplies to the editor. Load those faces on first use in the game.
		const TSharedRef<const FCompositeFont> Slate = FCoreStyle::GetDefaultFont();
		Out->FallbackTypeface = Slate->FallbackTypeface;
		Out->SubTypefaces = Slate->SubTypefaces;
		auto Script = [&](const TCHAR* File, std::initializer_list<FInt32Range> Blocks)
		{
			FCompositeSubFont& Sub = Out->SubTypefaces.AddDefaulted_GetRef();
			for (const FInt32Range& Block : Blocks) Sub.CharacterRanges.Add(Block);
			Sub.Typeface.Fonts.Emplace(FName(TEXT("Regular")), Root / File, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		};
		Script(TEXT("NotoSans-Regular.ttf"), { FInt32Range(0x017f, 0x0250), FInt32Range(0x1e00, 0x1f00),
			FInt32Range(0x03d0, 0x03e2), FInt32Range(0x03f0, 0x0400), FInt32Range(0x0460, 0x0500) });
		Script(TEXT("NotoSansCoptic-Regular.ttf"), { FInt32Range(0x03e2, 0x03f0) });
		Script(TEXT("NotoSansArmenian-Regular.ttf"), { FInt32Range(0x0530, 0x0590) });
		Script(TEXT("NotoSansHebrew-Regular.ttf"), { FInt32Range(0x0590, 0x0600) });
		Script(TEXT("NotoSansDevanagari-Regular.ttf"), { FInt32Range(0x0900, 0x0980) });
		Script(TEXT("NotoSansGeorgian-Regular.ttf"), { FInt32Range(0x10a0, 0x1100) });
		return Out;
	}();
	return Family;
}
}

FSlateFontInfo CalyxTypeface::Body(float Size, bool bBold)
{
	static const FName Regular(TEXT("Regular")), Bold(TEXT("Bold"));
	return FSlateFontInfo(CalyxFamily(), Size, bBold ? Bold : Regular);
}

FSlateFontInfo CalyxTypeface::Title(float Size)
{
	static const FName Display(TEXT("Title"));
	return FSlateFontInfo(CalyxFamily(), Size, Display);
}
