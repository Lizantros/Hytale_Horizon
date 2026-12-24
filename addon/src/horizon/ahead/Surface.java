package horizon.ahead;

import java.util.Arrays;

/**
 * What shows of a chunk from outside, as surfels (src/horizons/voxels.h). Caves stay out: whatever lies under a few solid
 * blocks counts as solid, so nothing is given away that one could not see from above.
 */
final class Surface {
    private static final int SIDE = Column.SIDE, HEIGHT = Column.HEIGHT, COVER = 4;
    private static final int LEAF = 6, WATER = 7, KINDS = 8, POST = 1023, SHINES = 0x70707;
    private static final int OPEN_SKY = 15, EVEN = 0x55, TINTED_WATER = 19, LAVA = 21, FALL = 5;
    private static final int[][] STEP = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};

    private static final int[] SIDES = {Look.WEST, Look.EAST, Look.NORTH, Look.SOUTH};

    /** Surfels of one node of 32 blocks in height, by kind. */
    static final class Node {
        int[][] of = new int[KINDS][];
        int[] count = new int[KINDS];
        final int[] columns = new int[SIDE];

        private void add(int x, int y, int z, int kind, int sky, int code, int color, int detail) {
            int[] list = of[kind];
            int at = count[kind]++ * 2;
            if (list == null || at + 2 > list.length) {
                list = of[kind] = list == null ? new int[256] : Arrays.copyOf(list, list.length * 2);
            }
            list[at] = x | y << 5 | z << 10 | kind << 15 | sky << 18 | code << 22;
            list[at + 1] = color | detail << 24;
            if (kind == Look.UP || kind >= LEAF) {
                columns[z] |= 1 << x;
            }
        }

        int total() {
            return Arrays.stream(count).sum();
        }
    }

    final Node[] node = new Node[HEIGHT / SIDE];
    private final long[] solid = new long[SIDE * SIDE * HEIGHT / 64], wet = new long[solid.length];
    /** The looks of the solid blocks and liquids at the four sides of the chunk, whose faces depend on the chunk beside it. */
    private Look[][] edge = new Look[4][SIDE * HEIGHT];
    private byte[][] edgeSky = new byte[4][SIDE * HEIGHT];
    private int[][] edgeTint = new int[4][SIDE * HEIGHT];
    private final int[] tint = new int[SIDE * SIDE];

    private static int cell(int x, int y, int z) {
        return x + SIDE * (z + SIDE * y);
    }

    private static boolean has(long[] set, int i) {
        return (set[i >> 6] >> i & 1) != 0;
    }

    /** Whether this cell hides the side of a block, or of a liquid, that lies against it. */
    private boolean hides(boolean liquid, int x, int y, int z) {
        int i = cell(x, y, z);
        return has(solid, i) || (liquid && has(wet, i));
    }

    Surface(Column from) {
        Look[] cells = new Look[SIDE * SIDE * HEIGHT];
        byte[] sky = new byte[cells.length];
        for (int z = 0; z < SIDE; z++) {
            for (int x = 0; x < SIDE; x++) {
                tint[x + SIDE * z] = from.tint(x, z);
                look(from, cells, sky, x, z);
            }
        }
        for (int y = 0; y < HEIGHT; y++) {
            for (int z = 0; z < SIDE; z++) {
                for (int x = 0; x < SIDE; x++) {
                    Look look = cells[cell(x, y, z)];
                    if (look != null && look != Look.AIR) {
                        show(cells, sky, look, x, y, z, look.kind == Look.Kind.WATER ? from.waterTint(x, y, z) : tint[x + SIDE * z]);
                    }
                }
            }
        }
    }

    /** One column of blocks from the sky down, until all below is solid. */
    private void look(Column from, Look[] cells, byte[] sky, int x, int z) {
        int cover = 0, light = OPEN_SKY * 2; // halves
        Look last = null;
        for (int y = HEIGHT - 1; y >= 0; y--) {
            if (last == null && y % SIDE == SIDE - 1 && from.empty(y - SIDE + 1)) {
                y -= SIDE - 1;
                for (int k = 0; k < SIDE; k++) {
                    sky[cell(x, y + k, z)] = (byte) (light / 2);
                }
                continue;
            }
            int i = cell(x, y, z);
            Look look = cover >= COVER ? last : from.at(x, y, z);
            cells[i] = look;
            sky[i] = (byte) (light / 2);
            switch (look.kind) {
                case CUBE -> {
                    solid[i >> 6] |= 1L << i;
                    last = look;
                    cover++;
                }
                case LEAVES -> light = Math.max(light - 2, 20);
                case WATER, LAVA -> {
                    wet[i >> 6] |= 1L << i;
                    light = Math.max(light - 1, 12);
                }
                default -> { }
            }
            if (look.kind == Look.Kind.CUBE || look.isLiquid()) {
                int place = look.kind == Look.Kind.WATER ? from.waterTint(x, y, z) : tint[x + SIDE * z];
                if (x == 0) keep(0, z + SIDE * y, look, light, place);
                if (x == SIDE - 1) keep(1, z + SIDE * y, look, light, place);
                if (z == 0) keep(2, x + SIDE * y, look, light, place);
                if (z == SIDE - 1) keep(3, x + SIDE * y, look, light, place);
            }
        }
    }

    private void keep(int side, int at, Look look, int light, int place) {
        edge[side][at] = look;
        edgeSky[side][at] = (byte) (light / 2);
        edgeTint[side][at] = place;
    }

    private Node nodeAt(int y) {
        int i = y / SIDE;
        return node[i] == null ? node[i] = new Node() : node[i];
    }

    private void show(Look[] cells, byte[] sky, Look look, int x, int y, int z, int place) {
        int light = sky[cell(x, y, z)];
        switch (look.kind) {
            case CUBE -> {
                for (int f = 0; f < Look.FACES; f++) {
                    int a = x + STEP[f][0], b = y + STEP[f][1], c = z + STEP[f][2];
                    if (((a | c) & ~31) != 0 || b < 0 || b >= HEIGHT || hides(false, a, b, c)) {
                        continue; // the edges come later, see write
                    }
                    face(look, f, x, y, z, sky[cell(a, b, c)], place);
                }
            }
            case WATER, LAVA -> {
                for (int f : SIDES) {
                    int a = x + STEP[f][0], c = z + STEP[f][2];
                    if (((a | c) & ~31) == 0 && !hides(true, a, y, c)) {
                        face(look, f, x, y, z, sky[cell(a, y, c)], place);
                    }
                }
                Look above = y + 1 < HEIGHT ? cells[cell(x, y + 1, z)] : Look.AIR;
                if (above != null && above.kind != Look.Kind.AIR && above.kind != Look.Kind.PLANT) {
                    return;
                }
                nodeAt(y).add(x, y & 31, z, WATER, light, look.kind == Look.Kind.LAVA ? LAVA : TINTED_WATER, colorOf(look, Look.UP, place), 255);
            }
            case LEAVES -> {
                if (!shows(cells, x, y, z)) {
                    return;
                }
                nodeAt(y).add(x, y & 31, z, LEAF, light, outward(cells, x, y, z), look.face[Look.UP].color(place), 230);
            }
            case PLANT -> nodeAt(y).add(x, y & 31, z, LEAF, light, 528, look.face[Look.UP].color(place), 60); // upright
            case POST -> nodeAt(y).add(x, y & 31, z, LEAF, light, POST, look.face[Look.UP].color(place), 130);
            default -> { }
        }
    }

    private void face(Look look, int f, int x, int y, int z, int light, int place) {
        nodeAt(y).add(x, y & 31, z, f, light, look.isLiquid() ? FALL : 0, colorOf(look, f, place), EVEN);
    }

    private static int colorOf(Look look, int f, int place) {
        int color = look.face[look.isLiquid() ? Look.UP : f].color(place);
        return look.shines ? color & 0xf8f8f8 | SHINES : color;
    }

    /** Whether a tuft of leaves is not deep inside a crown. */
    private boolean shows(Look[] cells, int x, int y, int z) {
        for (int[] step : STEP) {
            int a = x + step[0], b = y + step[1], c = z + step[2];
            if (((a | c) & ~31) != 0 || b < 0 || b >= HEIGHT) {
                return true;
            }
            Look beside = cells[cell(a, b, c)];
            if (beside == null || (beside.kind != Look.Kind.LEAVES && beside.kind != Look.Kind.CUBE)) {
                return true;
            }
        }
        return false;
    }

    /** Leaves point away from the others around them, and a little upwards: as add_leaves in voxels.c. */
    private static int outward(Look[] cells, int x, int y, int z) {
        float dx = 0, dy = 2, dz = 0;
        for (int c = Math.max(z - 2, 0); c <= Math.min(z + 2, 31); c++) {
            for (int b = Math.max(y - 2, 0); b <= Math.min(y + 2, HEIGHT - 1); b++) {
                for (int a = Math.max(x - 2, 0); a <= Math.min(x + 2, 31); a++) {
                    Look other = cells[cell(a, b, c)];
                    if (other != null && other.kind == Look.Kind.LEAVES) {
                        dx -= a - x;
                        dy -= b - y;
                        dz -= c - z;
                    }
                }
            }
        }
        int code = octahedral(dx, dy, dz);
        return code >= POST - 1 ? 0 : code; // these two mean something else
    }

    static int octahedral(float x, float y, float z) {
        float n = Math.abs(x) + Math.abs(y) + Math.abs(z);
        if (n < 1e-4f) {
            x = z = 0;
            y = n = 1;
        }
        x /= n;
        z /= n;
        if (y < 0) {
            float before = x;
            x = (1 - Math.abs(z)) * (x < 0 ? -1 : 1);
            z = (1 - Math.abs(before)) * (z < 0 ? -1 : 1);
        }
        return (int) ((x * 0.5f + 0.5f) * 31 + 0.5f) | (int) ((z * 0.5f + 0.5f) * 31 + 0.5f) << 5;
    }

    /** After this it only tells what is solid. */
    void forget() {
        Arrays.fill(node, null);
    }

    /** Adds the faces at the sides of the chunk, now that the ones beside it are known: in the order of `edge`. Once only. */
    void close(Surface west, Surface east, Surface north, Surface south) {
        Surface[] beside = {west, east, north, south};
        for (int side = 0; side < 4; side++) {
            for (int i = 0; i < SIDE * HEIGHT; i++) {
                Look look = edge[side][i];
                if (look == null) {
                    continue;
                }
                int along = i % SIDE, y = i / SIDE;
                int x = side == 0 ? 0 : side == 1 ? 31 : along, z = side == 2 ? 0 : side == 3 ? 31 : along;
                int a = side == 0 ? 31 : side == 1 ? 0 : along, c = side == 2 ? 31 : side == 3 ? 0 : along;
                if (!beside[side].hides(look.isLiquid(), a, y, c)) {
                    face(look, SIDES[side], x, y, z, edgeSky[side][i], edgeTint[side][i]);
                }
            }
        }
        edge = null;
        edgeSky = null;
        edgeTint = null;
    }
}
