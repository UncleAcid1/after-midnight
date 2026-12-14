Player 4: Jack in a white shirt, purple bandana, black hat and charcoal trousers.
Made from Jack's sprites (Game Data/Sprites) by recolouring his clothes only. To make it again,
from the top of the repository:

    python3 tools/recolor_players.py --preview /some/folder

(needs Python 3 with Pillow and numpy; the colours are in CHARACTERS at the top of the
script). Same file names, sizes and frame layout as Jack's:
  00128.png  the main sheet (1024x1408, 8 x 11 frames of 128x128)
  00130.png  the save statue (256x128, two 128x128 frames)
  00131.png  caught in a spider web (224x80, two 112x80 frames)
A missing file falls back to Jack's (player 4's falls back to player 2's first).
