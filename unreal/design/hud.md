# The screen during play

The heads-up display (HUD) is drawn in [HuntHUD.cpp](../Calyx/Source/Calyx/HuntHUD.cpp). The keys are in the [controls](../README.md#controls).

- A saved Seeker's health and active job share the upper left. A compass ribbon in the Reach takes the camera heading and points to people, threats and goals. In the Foundry, the boss uses that space and a circular view shows positions within the arena.
- **M** shows the whole Reach with relief painted from the ground heights. The field map distinguishes the old highway, open trails, Sunreach Camp, the ford relay and unvisited ground. The [western errand](west-reach.md) can be done in either order.
- A right-click on land places a teal pin on the map and compass. The [job panel](../Calyx/Source/Calyx/CalyxJobPanel.cpp) holds it locally while the Seeker is playing. Choosing a job, travelling and clearing a pin are independent actions.
- **J**, **M** and **B** share the journal tabs. At the Lodge board or Nell's forge, the offer opens at the side so the player can still see the person or place they approached. Clues stay in the journal after the brief on-screen message fades.
- **Esc** opens the desktop menu. Display, audio, key bindings, UI scale and camera settings sit over the current view. A saved Seeker can hold **F1** in the field to read the active weapon controls.
- [CalyxTypeface](../Calyx/Source/Calyx/CalyxTypeface.cpp) shares Fira Sans for readable text and Ysabeau SC for headings between Canvas and Slate. The [Noto Sans faces](https://github.com/notofonts/noto-fonts/tree/ffebf8c1ee449e544955a7e813c54f9b73848eac/hinted/ttf) cover additional characters in Seeker names. Slate's default fonts remain available for Arabic and East Asian names. The game ships the local fonts and license notices from `Content/Calyx/Type`.
- [Interface In Game](https://interfaceingame.com/games/horizon-zero-dawn/) supplied reference screens for the balance between exploration, combat and menu information. The map, symbols and UI elements are drawn for Calyx.
