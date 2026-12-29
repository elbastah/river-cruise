# river-cruise
final project - computer graphics, trinity college dublin

**controls**
- arrows - row and turn
- mouse - camera
- f - shark
- b - bird flock
- g - scorpion and frog
- t - swap jungle / desert
- j - skip downriver
- r - reset to start
- esc - quit

**original scene flow idea**

scene = x;
(infinite draw loop)
if (scene=x) then draw jungle; display fork in river; if (left) draw jungle; scene = x; if (right) draw cave; temp = scene; scene = y;
if (scene=y) then draw cave; once at end of cave if (temp=x) scene = z; if (temp=z) scene = x;
if (scene=z) then draw desert; display fork in river; if (left) draw desert; scene = z; if (right) draw cave; temp = scene; scene = y;
