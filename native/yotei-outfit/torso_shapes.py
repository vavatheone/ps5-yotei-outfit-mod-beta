"""Reference-space chest presets. Preset 1 is the unchanged original deformation."""
import math

from torso_preview import enlarge, smoothstep


def deform(vertex, amount, preset=1, *, inward=.85):
    if preset == 0:
        return tuple(vertex)
    if preset == 1:
        return enlarge(vertex, amount)
    if (preset != 2 or not math.isfinite(amount) or not 0 <= amount <= .75 or
            not math.isfinite(inward) or not 0 <= inward <= 1.5):
        raise ValueError("unsupported chest preset/amount")
    x,y,z = vertex
    side = math.copysign(1.,y)
    center_y,center_z = side*8.0,132.0
    dy,dz = y-center_y,z-center_z
    radius = math.hypot(dy,dz)
    if x <= 6 or radius >= 11 or abs(y) <= .5:
        return tuple(vertex)
    # Expand equally in the lateral and vertical directions before rounding the
    # forward surface. The seam/back support is zero and the outer join is smooth.
    blend = (1-smoothstep((radius-3.5)/7.5))*smoothstep((x-6)/5)*smoothstep((abs(y)-.5)/3)
    strength = amount/.4
    stretch = .4*strength*blend
    # Widen the outer contour without squeezing vertices into the cleavage.
    new_y,new_z = y+side*max(0.,abs(y)-8.)*stretch,z+dz*stretch
    new_radius = math.hypot(new_y-center_y,new_z-center_z)
    sphere_radius = 9.0
    cap = math.sqrt(max(0.,sphere_radius*sphere_radius-new_radius*new_radius))
    target_x = 11.0+cap
    # Retain a nonzero depth derivative so the lighting-frame inverse exists.
    new_x = x+.7*strength*blend*(target_x-x)
    # Pull the rounded lobes gently towards the centre after shaping, retaining
    # their depth/height and fading to zero at the seam and outer attachment.
    new_y -= side*inward*strength*blend
    return new_x,new_y,new_z
