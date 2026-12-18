# river-cruise
final project - computer graphics, trinity college dublin

**find assets**
- tex: bark, leaves (?), sand, riverbank ground, cave rock, water (?), boat wood, sky
- models: bird, boat (?)

**scene flow**

scene = x;
(infinite draw loop)
if (scene=x) then draw jungle; display fork in river; if (left) draw jungle; scene = x; if (right) draw cave; temp = scene; scene = y;
if (scene=y) then draw cave; once at end of cave if (temp=x) scene = z; if (temp=z) scene = x;
if (scene=z) then draw desert; display fork in river; if (left) draw desert; scene = z; if (right) draw cave; temp = scene; scene = y;