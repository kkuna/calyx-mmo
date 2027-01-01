// Original Calyx menu art, inked in code so the menus ship no image files: the wordmark, the receiver crest,
// equipment silhouettes and the feathered washes behind text. Everything except the two velvets is white with alpha, so a brush tint sets its colour.
// The item pictures are the exception to drawing in code: CalyxProfileIcons.inl holds them, rendered from the meshes she really wears.

namespace CalyxProfileUI
{
	enum class EArt : uint8
	{
		Wordmark, Bud, Crest,
		Spear, Bow, Maul, Pulse, Mender,
		Head, Chest, Gloves, Legs, Back,
		Salve, Herb, Coil,
		ChevronLeft, ChevronRight,
		Velvet, Slate, Shade, Plate, Lit, Streak, Rule,
		TileGlow, TileHalo, Better, Locked, Pip, PipEmpty,
		Count
	};

	// Collects strokes and shapes as one signed distance field, then reads it out as soft-edged coverage.
	class FInk
	{
	public:
		struct FPoint { float X, Y, Radius; };

		FInk(int32 InWidth, int32 InHeight, float InScale)
			: Scale(InScale)
			, Width(FMath::RoundToInt32(InWidth * InScale))
			, Height(FMath::RoundToInt32(InHeight * InScale))
		{
			Field.Init(1e6f, Width * Height);
		}

		FInk& Stroke(TConstArrayView<FPoint> Points, bool bCut = false)
		{
			for (int32 i = 0; i + 1 < Points.Num(); ++i)
			{
				const FPoint A = Points[i], B = Points[i + 1];
				const FVector2f Along(B.X - A.X, B.Y - A.Y);
				const float LengthSq = FMath::Max(Along.SizeSquared(), 1e-6f), Reach = FMath::Max(A.Radius, B.Radius);
				const FBox2f Bounds(FVector2f(FMath::Min(A.X, B.X) - Reach, FMath::Min(A.Y, B.Y) - Reach), FVector2f(FMath::Max(A.X, B.X) + Reach, FMath::Max(A.Y, B.Y) + Reach));
				Put(Bounds, bCut, [&](const FVector2f& At)
				{
					const FVector2f From = At - FVector2f(A.X, A.Y);
					const float T = FMath::Clamp(FVector2f::DotProduct(From, Along) / LengthSq, 0.f, 1.f);
					return (From - Along * T).Size() - FMath::Lerp(A.Radius, B.Radius, T);
				});
			}
			return *this;
		}

		// A cubic whose pen swells from Start through Middle to End.
		FInk& Curve(const FVector2f& P0, const FVector2f& P1, const FVector2f& P2, const FVector2f& P3, float Start, float Middle, float End, bool bCut = false)
		{
			TArray<FPoint, TInlineAllocator<21>> Points;
			for (int32 i = 0; i <= 20; ++i)
			{
				const float T = i / 20.f, U = 1.f - T;
				const FVector2f At = P0 * (U * U * U) + P1 * (3.f * U * U * T) + P2 * (3.f * U * T * T) + P3 * (T * T * T);
				Points.Add({ At.X, At.Y, Pen(T, Start, Middle, End) });
			}
			return Stroke(Points, bCut);
		}

		FInk& Arc(const FVector2f& Center, const FVector2f& Radii, float FromDegrees, float ToDegrees, float Start, float Middle, float End)
		{
			TArray<FPoint, TInlineAllocator<37>> Points;
			for (int32 i = 0; i <= 36; ++i)
			{
				const float T = i / 36.f, Angle = FMath::DegreesToRadians(FMath::Lerp(FromDegrees, ToDegrees, T));
				Points.Add({ Center.X + Radii.X * FMath::Cos(Angle), Center.Y + Radii.Y * FMath::Sin(Angle), Pen(T, Start, Middle, End) });
			}
			return Stroke(Points);
		}

		FInk& Fill(TConstArrayView<FVector2f> Shape, bool bCut = false)
		{
			FBox2f Bounds(ForceInit);
			for (const FVector2f& Point : Shape) Bounds += Point;
			Put(Bounds, bCut, [Shape](const FVector2f& At)
			{
				float Nearest = 1e9f, Side = 1.f;
				for (int32 i = 0, j = Shape.Num() - 1; i < Shape.Num(); j = i++)
				{
					const FVector2f Edge = Shape[j] - Shape[i], From = At - Shape[i];
					const float T = FMath::Clamp(FVector2f::DotProduct(From, Edge) / FMath::Max(Edge.SizeSquared(), 1e-6f), 0.f, 1.f);
					Nearest = FMath::Min(Nearest, (From - Edge * T).SizeSquared());
					if ((Shape[i].Y > At.Y) != (Shape[j].Y > At.Y) && At.X < Edge.X * From.Y / Edge.Y + Shape[i].X) Side = -Side;
				}
				return Side * FMath::Sqrt(Nearest);
			});
			return *this;
		}

		TArray<FColor> Pixels() const
		{
			TArray<FColor> Out;
			Out.Reserve(Field.Num());
			for (const float Distance : Field) Out.Add(FColor(255, 255, 255, uint8(FMath::RoundToInt32(255.f * FMath::Clamp(0.5f - Distance * Scale / 1.3f, 0.f, 1.f)))));
			return Out;
		}

		const float Scale;
		const int32 Width, Height;

	private:
		static float Pen(float T, float Start, float Middle, float End)
		{
			return FMath::Lerp(T < 0.5f ? Start : End, Middle, FMath::Sin(T * UE_PI));
		}

		template <typename DistanceType>
		void Put(const FBox2f& Bounds, bool bCut, DistanceType&& Distance)
		{
			const int32 X0 = FMath::Max(0, FMath::FloorToInt32((Bounds.Min.X - 2.f) * Scale)), X1 = FMath::Min(Width - 1, FMath::CeilToInt32((Bounds.Max.X + 2.f) * Scale));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt32((Bounds.Min.Y - 2.f) * Scale)), Y1 = FMath::Min(Height - 1, FMath::CeilToInt32((Bounds.Max.Y + 2.f) * Scale));
			for (int32 Y = Y0; Y <= Y1; ++Y)
				for (int32 X = X0; X <= X1; ++X)
				{
					float& Cell = Field[Y * Width + X];
					const float Here = Distance(FVector2f((X + 0.5f) / Scale, (Y + 0.5f) / Scale));
					Cell = bCut ? FMath::Max(Cell, -Here) : FMath::Min(Cell, Here);
				}
		}

		TArray<float> Field;
	};

	class FProfileArt
	{
	public:
		FProfileArt()
		{
			DrawBrand();
			DrawWeapons();
			DrawArmor();
			DrawGoods();
			DrawWashes();
			DrawTiles();
			UnpackIcons();
		}

		FSlateBrush Picture(EArt Art, const FVector2f& Size, const FLinearColor& Tint = FLinearColor::White) const
		{
			return FSlateImageBrush(Texture(Art), Size, Tint);
		}

		// Nine-slice. The margins stop just short of the middle so the stretched centre always samples a real texel.
		FSlateBrush Slice(EArt Art, const FMargin& Margin, const FLinearColor& Tint) const
		{
			return FSlateBoxBrush(Texture(Art), Margin, Tint);
		}

		static EArt ForSlot(ECalSlot Slot)
		{
			switch (Slot)
			{
			case ECalSlot::Secondary: return EArt::Bow;
			case ECalSlot::Head:      return EArt::Head;
			case ECalSlot::Chest:     return EArt::Chest;
			case ECalSlot::Gloves:    return EArt::Gloves;
			case ECalSlot::Legs:      return EArt::Legs;
			case ECalSlot::Back:      return EArt::Back;
			default:                  return EArt::Spear;
			}
		}

		static EArt ForItem(ECalItem Item)
		{
			switch (Item)
			{
			case ECalItem::ArcSpear:     return EArt::Spear;
			case ECalItem::HunterBow:    return EArt::Bow;
			case ECalItem::ShockMaul:    return EArt::Maul;
			case ECalItem::PulseStaff:   return EArt::Pulse;
			case ECalItem::MenderStaff:  return EArt::Mender;
			case ECalItem::HealingSalve: return EArt::Salve;
			case ECalItem::Sunleaf:      return EArt::Herb;
			default:                     return CalyxGear::IsCoil(Item) ? EArt::Coil : ForSlot(CalyxGear::Info(Item).Slot);
			}
		}

		// The item as it looks in the world. Falls back to its silhouette if a picture is missing.
		FSlateBrush Portrait(ECalItem Item, const FVector2f& Size) const
		{
			UTexture2D* Made = Portraits[int32(Item)].Get();
			return FSlateImageBrush(Made ? Made : Texture(ForItem(Item)), Size);
		}

		FSlateBrush ShardPicture(const FVector2f& Size) const { return FSlateImageBrush(Shards.Get(), Size); }
		FSlateBrush SalvagePicture(const FVector2f& Size) const { return FSlateImageBrush(Salvage.Get(), Size); }

	private:
		using P = FInk::FPoint;
		using V = FVector2f;

		UTexture2D* Texture(EArt Art) const { return Textures[int32(Art)].Get(); }

		void Keep(EArt Art, const FInk& Ink)
		{
			Keep(Art, Ink.Width, Ink.Height, Ink.Pixels(), 4);
		}

		void Keep(EArt Art, int32 Width, int32 Height, TArray<FColor> Pixels, int32 MipCount = 1)
		{
			Textures[int32(Art)] = TStrongObjectPtr<UTexture2D>(MakeTexture(Width, Height, MoveTemp(Pixels), MipCount));
		}

		static UTexture2D* MakeTexture(int32 Width, int32 Height, TArray<FColor> Pixels, int32 MipCount)
		{
			UTexture2D* Made = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
			if (!Made) return nullptr;
			FTexturePlatformData* Data = Made->GetPlatformData();
			for (int32 Level = 0; Level < MipCount; ++Level)
			{
				if (Level > 0)
				{
					// Small mips keep the thin strokes smooth in a 960x540 window.
					const int32 FromWidth = Width;
					Width = FMath::Max(1, Width / 2);
					Height = FMath::Max(1, Height / 2);
					TArray<FColor> Half;
					Half.Reserve(Width * Height);
					for (int32 Y = 0; Y < Height; ++Y)
						for (int32 X = 0; X < Width; ++X)
						{
							const int32 At = Y * 2 * FromWidth + X * 2;
							// Clear pixels must not lend their colour to an edge.
							int32 R = 0, G = 0, B = 0, A = 0;
							for (const int32 From : { At, At + 1, At + FromWidth, At + FromWidth + 1 })
							{
								const FColor& One = Pixels[From];
								R += One.R * One.A;
								G += One.G * One.A;
								B += One.B * One.A;
								A += One.A;
							}
							Half.Add(A > 0 ? FColor(uint8(R / A), uint8(G / A), uint8(B / A), uint8((A + 2) / 4)) : WithoutAlpha(Pixels[At]));
						}
					Pixels = MoveTemp(Half);
					Data->Mips.Add(new FTexture2DMipMap(Width, Height, 1));
				}
				const int64 Bytes = int64(Pixels.Num()) * int64(sizeof(FColor));
				FByteBulkData& Bulk = Data->Mips[Level].BulkData;
				Bulk.Lock(LOCK_READ_WRITE);
				FMemory::Memcpy(Bulk.Realloc(Bytes), Pixels.GetData(), Bytes);
				Bulk.Unlock();
			}
			Made->SRGB = true;
			Made->LODGroup = TEXTUREGROUP_UI;
			Made->Filter = MipCount > 1 ? TF_Trilinear : TF_Bilinear;
			Made->AddressX = Made->AddressY = TA_Clamp;
			Made->NeverStream = true;
			Made->UpdateResource();
			return Made;
		}

		static FColor WithoutAlpha(const FColor& Color) { return FColor(Color.R, Color.G, Color.B, 0); }

		void UnpackIcons()
		{
			constexpr int32 Plane = PackedIconSide * PackedIconSide;
			const UEnum* Kinds = StaticEnum<ECalItem>();
			TArray<uint8> Packed, Raw;
			Raw.SetNumUninitialized(Plane * 4);
			for (const FPackedIcon& Icon : PackedIcons)
			{
				const uint32 Length = uint32(FCStringAnsi::Strlen(Icon.Data));
				Packed.SetNumUninitialized(int32(FBase64::GetDecodedDataSize(Icon.Data, Length)));
				if (Packed.Num() != Icon.Packed || !FBase64::Decode(Icon.Data, Length, Packed.GetData())
					|| !FCompression::UncompressMemory(NAME_Zlib, Raw.GetData(), Raw.Num(), Packed.GetData(), Packed.Num()))
				{
					continue;
				}
				// Every byte was stored as its difference from the mean of the pixel to the left and the one above.
				for (int32 Channel = 0; Channel < 4; ++Channel)
				{
					uint8* To = Raw.GetData() + Channel * Plane;
					for (int32 Y = 0; Y < PackedIconSide; ++Y)
						for (int32 X = 0; X < PackedIconSide; ++X, ++To)
							*To = uint8(*To + ((X > 0 ? To[-1] : 0) + (Y > 0 ? To[-PackedIconSide] : 0)) / 2);
				}
				TArray<FColor> Pixels;
				Pixels.Reserve(Plane);
				auto Wide = [](uint8 Six) { return uint8((Six * 255 + 31) / 63); };
				for (int32 I = 0; I < Plane; ++I)
				{
					Pixels.Add(FColor(Wide(Raw[Plane * 2 + I]), Wide(Raw[Plane + I]), Wide(Raw[I]), Wide(Raw[Plane * 3 + I])));
				}
				TStrongObjectPtr<UTexture2D> Made(MakeTexture(PackedIconSide, PackedIconSide, MoveTemp(Pixels), 4));
				const FString Name(Icon.Name);
				if (Name == TEXT("Shards")) Shards = MoveTemp(Made);
				else if (Name == TEXT("Salvage")) Salvage = MoveTemp(Made);
				else if (const int64 Kind = Kinds ? Kinds->GetValueByNameString(Name) : INDEX_NONE; Kind > 0 && Kind < int64(ECalItem::Count)) Portraits[Kind] = MoveTemp(Made);
			}
		}

		// The parts of an item tile. The frame itself is a rounded box, so it stays crisp at every size.
		void DrawTiles()
		{
			constexpr float Side = 64.f;
			KeepMask(EArt::TileGlow, 64, 64, [](float X, float Y)
			{
				constexpr float Round = 7.f;
				const FVector2f Q(FMath::Abs(X - Side / 2) - Side / 2 + Round, FMath::Abs(Y - Side / 2) - Side / 2 + Round);
				const float Depth = Round - FVector2f(FMath::Max(Q.X, 0.f), FMath::Max(Q.Y, 0.f)).Size() - FMath::Min(FMath::Max(Q.X, Q.Y), 0.f);
				return Depth < 0.f ? 0.f : FMath::Square(1.f - FMath::Clamp(Depth / 20.f, 0.f, 1.f));
			});
			KeepMask(EArt::TileHalo, 64, 64, [](float X, float Y)
			{
				return FMath::Square(1.f - FMath::SmoothStep(0.f, 1.f, FVector2f(X - Side / 2, Y - Side / 2).Size() / (Side * 0.62f)));
			});

			FInk Better(32, 32, 2.f);
			Better.Fill({ V(16, 4), V(28, 17), V(20.5f, 17), V(20.5f, 28), V(11.5f, 28), V(11.5f, 17), V(4, 17) });
			Keep(EArt::Better, Better);

			FInk Locked(32, 32, 2.f);
			Locked.Arc(V(16, 13), V(6, 7), -180, 0, 2, 2, 2).Fill({ V(7, 14), V(25, 14), V(25, 28), V(7, 28) }).Stroke({ P{ 16, 19, 1.9f }, P{ 16, 23.5f, 1.2f } }, true);
			Keep(EArt::Locked, Locked);

			FInk Pip(16, 16, 4.f), PipEmpty(16, 16, 4.f);
			Pip.Stroke({ P{ 8, 8, 6 }, P{ 8, 8.1f, 6 } });
			PipEmpty.Arc(V(8, 8), V(5.2f, 5.2f), 0, 360, 1.1f, 1.1f, 1.1f);
			Keep(EArt::Pip, Pip);
			Keep(EArt::PipEmpty, PipEmpty);
		}

		void DrawBrand()
		{
			FInk Word(628, 136, 1.5f); // cap height runs from 20 to 116
			Word.Arc(V(66, 68), V(46, 48), -52, -308, 5.2f, 7.6f, 5.2f);
			Word.Fill({ V(86, 0), V(130, 0), V(130, 44), V(101, 41) }, true).Fill({ V(86, 136), V(130, 136), V(130, 92), V(101, 95) }, true);
			Word.Stroke({ P{ 190, 8, 2.4f }, P{ 146, 122, 3.4f } }).Stroke({ P{ 188, 8, 5 }, P{ 234, 122, 8.4f } }); // an A with no bar
			Word.Stroke({ P{ 294, 8, 8.2f }, P{ 294, 64, 6.6f }, P{ 294, 126, 8.2f } }).Fill({ V(290, 104), V(344, 108), V(353, 96), V(350, 116), V(290, 116) });
			Word.Stroke({ P{ 444, 82, 5 }, P{ 444, 126, 7.6f } }); // the Y opens like a calyx around its bud
			Word.Curve(V(444, 80), V(420, 74), V(398, 50), V(392, 14), 4.6f, 8.2f, 1).Curve(V(444, 80), V(468, 74), V(490, 50), V(496, 14), 4.6f, 8.2f, 1);
			Word.Curve(V(534, 8), V(560, 42), V(576, 84), V(608, 126), 7.4f, 6.6f, 8.4f).Curve(V(608, 10), V(580, 42), V(562, 84), V(532, 126), 3.2f, 3, 3.4f);
			Word.Fill({ V(130, 0), V(628, 0), V(628, 20), V(130, 20) }, true).Fill({ V(130, 116), V(628, 116), V(628, 136), V(130, 136) }, true);
			Keep(EArt::Wordmark, Word);

			FInk Bud(628, 136, 1.5f);
			Bud.Stroke({ P{ 444, 18, 0.4f }, P{ 444, 40, 8.4f }, P{ 444, 62, 0.6f } });
			Keep(EArt::Bud, Bud);

			FInk Crest(96, 96, 2.f); // a receiver dish cupped by sepals
			Crest.Arc(V(48, 40), V(25, 25), -62, 242, 1.1f, 2.1f, 1.1f).Arc(V(48, 40), V(33, 33), 20, 64, 0.7f, 1.3f, 0.7f).Arc(V(48, 40), V(33, 33), 116, 160, 0.7f, 1.3f, 0.7f);
			Crest.Stroke({ P{ 48, 22, 0.5f }, P{ 48, 38, 6.2f }, P{ 48, 56, 1 } });
			Crest.Curve(V(48, 64), V(36, 62), V(28, 52), V(27, 36), 1.4f, 3.6f, 0.5f).Curve(V(48, 64), V(60, 62), V(68, 52), V(69, 36), 1.4f, 3.6f, 0.5f);
			Crest.Stroke({ P{ 48, 62, 2 }, P{ 48, 78, 1.5f }, P{ 48, 92, 0.5f } });
			Crest.Curve(V(48, 84), V(40, 83), V(34, 79), V(31, 73), 0.8f, 2.4f, 0.4f).Curve(V(48, 84), V(56, 83), V(62, 79), V(65, 73), 0.8f, 2.4f, 0.4f);
			Keep(EArt::Crest, Crest);

			FInk Left(32, 32, 2.f), Right(32, 32, 2.f);
			Left.Stroke({ P{ 20, 7, 1.2f }, P{ 11, 16, 2.1f }, P{ 20, 25, 1.2f } });
			Right.Stroke({ P{ 12, 7, 1.2f }, P{ 21, 16, 2.1f }, P{ 12, 25, 1.2f } });
			Keep(EArt::ChevronLeft, Left);
			Keep(EArt::ChevronRight, Right);
		}

		void DrawWeapons()
		{
			FInk Spear(64, 64, 2.f);
			Spear.Stroke({ P{ 10, 55, 1.8f }, P{ 42, 22, 1.8f } }).Fill({ V(39, 19), V(56, 7), V(45, 25) });
			Spear.Stroke({ P{ 37, 20, 1.3f }, P{ 44, 27, 1.3f } }).Stroke({ P{ 30, 28, 1.1f }, P{ 36, 34, 1.1f } });
			Keep(EArt::Spear, Spear);

			FInk Bow(64, 64, 2.f);
			Bow.Curve(V(14, 10), V(40, 10), V(54, 26), V(54, 50), 1.2f, 2.7f, 1.2f).Stroke({ P{ 14, 10, 0.8f }, P{ 54, 50, 0.8f } });
			Bow.Stroke({ P{ 12, 52, 1.3f }, P{ 46, 18, 1.3f } }).Fill({ V(43, 15), V(52, 12), V(49, 21) });
			Bow.Stroke({ P{ 12, 52, 1 }, P{ 11, 45, 1.2f } }).Stroke({ P{ 12, 52, 1 }, P{ 19, 53, 1.2f } });
			Keep(EArt::Bow, Bow);

			FInk Maul(64, 64, 2.f);
			Maul.Stroke({ P{ 13, 55, 2 }, P{ 39, 25, 2 } }).Fill({ V(28, 15), V(38, 6), V(57, 25), V(48, 35) }).Stroke({ P{ 33, 9, 1 }, P{ 52, 31, 1 } }, true);
			Keep(EArt::Maul, Maul);

			FInk Pulse(64, 64, 2.f);
			Pulse.Stroke({ P{ 14, 57, 1.9f }, P{ 33, 33, 1.9f } }).Arc(V(41, 23), V(12, 12), 100, 400, 1.4f, 2.3f, 1.4f);
			Pulse.Stroke({ P{ 41, 23, 3.6f }, P{ 41, 23.1f, 3.6f } }).Arc(V(41, 23), V(19, 19), -75, -15, 0.7f, 1.3f, 0.7f);
			Keep(EArt::Pulse, Pulse);

			FInk Mender(64, 64, 2.f);
			Mender.Stroke({ P{ 16, 57, 1.9f }, P{ 34, 32, 1.9f } });
			Mender.Curve(V(34, 32), V(40, 22), V(36, 12), V(46, 7), 1.9f, 2.2f, 1).Curve(V(46, 7), V(56, 8), V(56, 20), V(47, 21), 1, 2, 1);
			Mender.Curve(V(33, 33), V(44, 34), V(50, 32), V(55, 25), 1, 3.6f, 0.5f).Curve(V(27, 42), V(20, 40), V(15, 34), V(14, 27), 1, 3.2f, 0.5f);
			Keep(EArt::Mender, Mender);
		}

		void DrawArmor()
		{
			FInk Head(64, 64, 2.f);
			Head.Fill({ V(13, 38), V(14, 25), V(22, 13), V(32, 9), V(42, 13), V(50, 25), V(51, 38), V(44, 38), V(41, 32), V(23, 32), V(20, 38) });
			Head.Fill({ V(13, 41), V(20, 41), V(23, 55), V(16, 50) }).Fill({ V(51, 41), V(44, 41), V(41, 55), V(48, 50) }).Stroke({ P{ 32, 8, 1 }, P{ 32, 29, 1 } }, true);
			Keep(EArt::Head, Head);

			FInk Chest(64, 64, 2.f);
			Chest.Fill({ V(18, 9), V(25, 13), V(32, 19), V(39, 13), V(46, 9), V(57, 18), V(52, 31), V(47, 29), V(47, 53), V(32, 57), V(17, 53), V(17, 29), V(12, 31), V(7, 18) });
			Chest.Stroke({ P{ 32, 22, 0.9f }, P{ 32, 58, 0.9f } }, true).Stroke({ P{ 18, 42, 0.9f }, P{ 46, 42, 0.9f } }, true);
			Keep(EArt::Chest, Chest);

			FInk Gloves(64, 64, 2.f);
			Gloves.Fill({ V(18, 56), V(17, 38), V(14, 27), V(18, 25), V(23, 32), V(23, 11), V(28, 10), V(30, 24), V(32, 8), V(37, 8), V(37, 24), V(41, 11), V(46, 12), V(44, 28), V(48, 20), V(52, 23), V(46, 40), V(44, 56) });
			Gloves.Stroke({ P{ 14, 45, 1 }, P{ 50, 45, 1 } }, true);
			Keep(EArt::Gloves, Gloves);

			FInk Legs(64, 64, 2.f);
			Legs.Fill({ V(13, 8), V(29, 8), V(29, 40), V(30, 50), V(30, 56), V(10, 56), V(11, 50), V(18, 46), V(14, 26) });
			Legs.Fill({ V(35, 8), V(51, 8), V(50, 26), V(46, 46), V(53, 50), V(54, 56), V(34, 56), V(34, 50), V(35, 40) }).Stroke({ P{ 12, 27, 0.9f }, P{ 53, 27, 0.9f } }, true);
			Keep(EArt::Legs, Legs);

			FInk Back(64, 64, 2.f);
			Back.Fill({ V(21, 9), V(32, 14), V(43, 9), V(49, 20), V(55, 49), V(48, 45), V(46, 56), V(39, 48), V(32, 58), V(25, 48), V(18, 56), V(16, 45), V(9, 49), V(15, 20) });
			Back.Curve(V(24, 18), V(30, 23), V(34, 23), V(40, 18), 1, 1.2f, 1, true);
			Keep(EArt::Back, Back);
		}

		void DrawGoods()
		{
			FInk Salve(64, 64, 2.f);
			Salve.Fill({ V(22, 19), V(42, 19), V(51, 32), V(51, 49), V(45, 56), V(19, 56), V(13, 49), V(13, 32) }).Fill({ V(21, 9), V(43, 9), V(43, 15), V(21, 15) });
			Salve.Stroke({ P{ 32, 30, 0.6f }, P{ 32, 39, 5 }, P{ 32, 48, 0.8f } }, true);
			Keep(EArt::Salve, Salve);

			FInk Herb(64, 64, 2.f);
			Herb.Curve(V(32, 58), V(31, 44), V(33, 26), V(32, 8), 1.5f, 1.5f, 0.5f);
			Herb.Curve(V(32, 46), V(22, 46), V(14, 40), V(11, 30), 0.8f, 4.8f, 0.4f).Curve(V(32, 46), V(42, 46), V(50, 40), V(53, 30), 0.8f, 4.8f, 0.4f);
			Herb.Curve(V(32, 31), V(24, 30), V(19, 24), V(18, 15), 0.8f, 3.8f, 0.4f).Curve(V(32, 31), V(40, 30), V(45, 24), V(46, 15), 0.8f, 3.8f, 0.4f);
			Keep(EArt::Herb, Herb);

			FInk Coil(64, 64, 2.f);
			Coil.Arc(V(32, 32), V(21, 21), -70, 250, 1.3f, 2.5f, 1.3f).Arc(V(32, 32), V(13, 13), 110, 430, 1.2f, 2.2f, 1.2f).Stroke({ P{ 32, 32, 4 }, P{ 32, 32.1f, 4 } });
			Keep(EArt::Coil, Coil);
		}

		template <typename AlphaType>
		void KeepMask(EArt Art, int32 Width, int32 Height, AlphaType&& Alpha)
		{
			TArray<FColor> Pixels;
			Pixels.Reserve(Width * Height);
			for (int32 Y = 0; Y < Height; ++Y)
				for (int32 X = 0; X < Width; ++X) Pixels.Add(FColor(255, 255, 255, uint8(FMath::RoundToInt32(255.f * FMath::Clamp(Alpha(X + 0.5f, Y + 0.5f), 0.f, 1.f)))));
			Keep(Art, Width, Height, MoveTemp(Pixels));
		}

		void DrawWashes()
		{
			constexpr float Size = 48.f;
			auto Feather = [](float X, float Y)
			{
				return FMath::SmoothStep(0.f, 12.f, FMath::Min(X, Size - X)) * FMath::SmoothStep(0.f, 12.f, FMath::Min(Y, Size - Y));
			};
			KeepMask(EArt::Plate, 48, 48, Feather);
			KeepMask(EArt::Lit, 48, 48, [Feather](float X, float Y)
			{
				const float Baseline = (Y > 45.f && Y < 47.f) ? FMath::SmoothStep(0.f, 16.f, FMath::Min(X, Size - X)) : 0.f;
				return FMath::Max(Feather(X, Y) * 0.2f, Baseline);
			});
			KeepMask(EArt::Streak, 256, 32, [](float X, float Y)
			{
				const float Fade = 1.f - FMath::SmoothStep(0.15f, 1.f, X / 256.f);
				const float Body = Fade * 0.26f * FMath::SmoothStep(0.f, 5.f, FMath::Min(Y, 32.f - Y));
				return FMath::Max(Body, Y > 30.f && Y < 31.f ? Fade * 0.9f : 0.f);
			});
			KeepMask(EArt::Rule, 256, 4, [](float X, float) { return 1.f - FMath::SmoothStep(0.05f, 1.f, X / 256.f); });
			KeepMask(EArt::Shade, 4, 64, [](float, float Y) { return FMath::Pow(1.f - Y / 64.f, 1.5f); });
			DrawVelvet(EArt::Velvet, FLinearColor(13.f, 10.f, 11.f), FLinearColor(70.f, 20.f, 24.f));
			DrawVelvet(EArt::Slate, FLinearColor(13.f, 13.f, 15.f), FLinearColor(27.f, 27.f, 30.f)); // the same cloth behind gear, where quality colours have to read true
		}

		// Charcoal that warms low on the page, to oxblood at the front door, with a torn, feathered edge on the right.
		void DrawVelvet(EArt Art, const FLinearColor& Cold, const FLinearColor& Hot)
		{
			auto Hash = [](double X, double Y) { return float(FMath::Frac(FMath::Sin(X * 127.1 + Y * 311.7) * 43758.5453)); };
			auto Grain = [&Hash](float X, float Y)
			{
				const float I = FMath::FloorToFloat(X), J = FMath::FloorToFloat(Y), U = FMath::SmoothStep(0.f, 1.f, X - I), W = FMath::SmoothStep(0.f, 1.f, Y - J);
				return FMath::Lerp(FMath::Lerp(Hash(I, J), Hash(I + 1, J), U), FMath::Lerp(Hash(I, J + 1), Hash(I + 1, J + 1), U), W);
			};
			constexpr int32 Side = 256;
			TArray<FColor> Pixels;
			Pixels.Reserve(Side * Side);
			for (int32 Y = 0; Y < Side; ++Y)
				for (int32 X = 0; X < Side; ++X)
				{
					const float U = (X + 0.5f) / Side, W = (Y + 0.5f) / Side;
					const float Fibre = Grain(U * 3.f + 7.f, W * 5.f) * 0.65f + Grain(U * 9.f, W * 13.f + 3.f) * 0.35f;
					const float Edge = 0.5f + (Fibre - 0.5f) * 0.16f;
					const float Alpha = 0.94f * FMath::Pow(1.f - FMath::SmoothStep(Edge - 0.12f, 1.f, U), 1.25f);
					const float Warm = FMath::Min(1.f, (1.f - FMath::SmoothStep(0.1f, 1.05f, FVector2f((U - 0.34f) * 1.25f, W - 0.86f).Size())) * (0.55f + 0.6f * Fibre));
					const float Dither = (Hash(X, Y) - 0.5f) * 1.5f; // hides banding across a full-height wash
					auto Channel = [Dither](float Value) { return uint8(FMath::Clamp(FMath::RoundToInt32(Value + Dither), 0, 255)); };
					Pixels.Add(FColor(Channel(FMath::Lerp(Cold.R, Hot.R, Warm)), Channel(FMath::Lerp(Cold.G, Hot.G, Warm)), Channel(FMath::Lerp(Cold.B, Hot.B, Warm)), Channel(Alpha * 255.f)));
				}
			Keep(Art, Side, Side, MoveTemp(Pixels));
		}

		TStrongObjectPtr<UTexture2D> Textures[int32(EArt::Count)]; // brushes do not keep their texture alive
		TStrongObjectPtr<UTexture2D> Portraits[int32(ECalItem::Count)];
		TStrongObjectPtr<UTexture2D> Shards, Salvage;
	};
}
