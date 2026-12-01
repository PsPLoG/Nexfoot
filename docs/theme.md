# Theme

The THEME page changes the colours and style of the main page and the screen
brightness. Settings are stored in VM (ID 107) and survive power cycles.

## Open the page

1. Hold the edit key to enter edit mode. The first page is P0 (preset, BT,
   pedal mode, calibration).
2. Press the edit key briefly. The top bar shows `THEME`.
3. Press it briefly again to return to P0. Pressing an encoder goes to that
   encoder's edit pages, as on P0.

The theme is saved when you leave the THEME page or edit mode.

## Encoders

| Encoder | Setting | Values |
| --- | --- | --- |
| 1 TARGET | What encoder 2 controls | CARD1-CARD4, TOP (top bar), BACK (background colour), BG IMG (main image) |
| 2 COLOR / SHOW | Colour of the target or main image visibility | DEFAULT, RED, ORANGE, YELLOW, LIME, GREEN, TEAL, CYAN, SKY, BLUE, NAVY, PURPLE, MAGENTA, PINK, WHITE, GRAY, BLACK / ON, OFF |
| 3 STYLE | Card style | AUTO, CLASSIC, MINIMAL, CLEAR |
| 4 LIGHT | Backlight | 10-100 % |

The COLOR card shows the selected colour. DEFAULT keeps the built-in colour:
the slot colour for cards, black for the top bar and background, and the effect
colour for GT-1000 cards.

To show or hide the uploaded main background, select **BG IMG** with encoder 1
and turn encoder 2 to set **SHOW** to **ON** or **OFF**. OFF also hides the part
of the main image that fills the header. Uploaded artwork stays in flash.
Individual switch images and an uploaded banner can still be shown. The setting
defaults to ON and is saved when you leave the THEME page.

## Styles

- **AUTO**: GT-1000 cards are drawn as effect cards (block, TYPE, value panel);
  other cards are value cards.
- **CLASSIC**: every card is a value card, including GT-1000 assignments.
- **MINIMAL**: cards on the background colour with a coloured outline and
  text. GT-1000 cards keep their layout with the colour on the header band.
- **CLEAR**: uses the MINIMAL layout. On cards with custom artwork, the centre
  shows the image at full strength behind the GTX TYPE text or MIDI value.
  The panels blend 25% panel colour over 75% artwork.

Top-bar text switches between black and white for contrast with its colour.

## Brightness

Below 100 %, PB9 (backlight, active low) is driven by TIMER2 PWM at 20 kHz.
At 100 % it is a plain GPIO as before. The PWM is released before the
backlight is switched off and on power-off.
