package horizon.ahead;

/** What a block or a fluid looks like from afar. */
final class Look {
    enum Kind { AIR, CUBE, LEAVES, PLANT, POST, WATER, LAVA }

    /** The order of the faces in a surfel, see src/horizons/voxels.h. */
    static final int WEST = 0, EAST = 1, DOWN = 2, UP = 3, NORTH = 4, SOUTH = 5, FACES = 6;
    /** In the color of a surfel: that lamps shine on it. The lowest bits of the others then tell their light, not its color. */
    static final int LIT = 0x10000;
    static final Look AIR = new Look(Kind.AIR);

    /** Part of a face that takes a tint: all of its texture, or a mask that lies over it. */
    static final class Face {
        float[] rgb = {0.5f, 0.5f, 0.5f};
        float[] mask; // the mean color of the mask, and how much of the face it covers
        float over;
        float[] tint = {1, 1, 1};
        float biome; // how much of the tint is that of the place, from 0 to 1

        int color(int place) {
            int all = 0;
            for (int i = 0; i < 3; i++) {
                float local = (place >> (16 - 8 * i) & 255) / 255f, t = tint[i] * (1 - biome) + local * biome;
                float value = mask == null ? rgb[i] * t : rgb[i] * (1 - over) + mask[i] * t * over;
                all |= Math.round(Math.clamp(value, 0f, 1f) * 255) << (8 * i);
            }
            return all & ~LIT; // red in the lowest bits, as in a surfel
        }
    }

    final Kind kind;
    final Face[] face = new Face[FACES];
    boolean shines;

    Look(Kind kind) {
        this.kind = kind;
    }

    boolean isLiquid() {
        return kind == Kind.WATER || kind == Kind.LAVA;
    }
}
