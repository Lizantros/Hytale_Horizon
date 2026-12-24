package horizon.ahead;

import com.hypixel.hytale.protocol.BlockMaterial;
import com.hypixel.hytale.protocol.Color;
import com.hypixel.hytale.protocol.ColorLight;
import com.hypixel.hytale.protocol.DrawType;
import com.hypixel.hytale.protocol.ShaderType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockTypeTextures;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.CustomModelTexture;
import com.hypixel.hytale.server.core.asset.type.environment.config.Environment;
import com.hypixel.hytale.server.core.asset.type.fluid.Fluid;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

/** Finds out what the blocks and fluids of the game look like, each of them once. */
final class Looks {
    private static final String[] SHAPED = {"Stairs", "Roof", "Half", "Slab", "Beam", "Wall", "Slope", "Ramp"};
    private static final String[] UPRIGHT = {"Trunk", "Branch", "Log", "Fence", "Post", "Pillar"};

    private static final int UNKNOWN = 0; // the environment of places that have none; its water is nearly black
    private static final int PLAIN_WATER = 0x1983d9; // where the environment has none, the weather decides: most lakes have this

    private final Textures textures = new Textures();
    private final Map<Integer, Look> block = new ConcurrentHashMap<>(), fluid = new ConcurrentHashMap<>();
    private final Map<Integer, Integer> water = new ConcurrentHashMap<>();

    Look ofBlock(int id) {
        return id == 0 ? Look.AIR : block.computeIfAbsent(id, i -> look((BlockType) BlockType.getAssetMap().getAsset(i)));
    }

    Look ofFluid(int id) {
        return id == 0 ? Look.AIR : fluid.computeIfAbsent(id, i -> look((Fluid) Fluid.getAssetMap().getAsset(i)));
    }

    /** The color of the water of an environment, as in Column.waterTint. */
    int waterOf(int environment) {
        return water.computeIfAbsent(environment, i -> {
            Environment place = i == UNKNOWN ? null : (Environment) Environment.getAssetMap().getAsset(i);
            Color tint = place == null ? null : place.getWaterTint();
            return tint == null ? PLAIN_WATER : (tint.red & 255) << 16 | (tint.green & 255) << 8 | tint.blue & 255;
        });
    }

    private static boolean has(String name, String[] words) {
        for (String word : words) {
            if (name.contains(word)) {
                return true;
            }
        }
        return false;
    }

    private static boolean has(ShaderType[] effects, ShaderType... wanted) {
        for (int i = 0; effects != null && i < effects.length; i++) {
            for (ShaderType w : wanted) {
                if (effects[i] == w) {
                    return true;
                }
            }
        }
        return false;
    }

    private static Look.Kind kindOf(BlockType type) {
        DrawType draws = type.getDrawType();
        if (draws == DrawType.Cube || draws == DrawType.CubeWithModel) {
            return Look.Kind.CUBE;
        }
        if (draws != DrawType.Model) {
            return Look.Kind.AIR;
        }
        String id = type.getId() == null ? "" : type.getId();
        if ("Leaves".equals(type.getGroup()) || id.contains("Leaves")) {
            return Look.Kind.LEAVES;
        }
        if (has(type.getEffect(), ShaderType.Wind, ShaderType.WindAttached, ShaderType.WindRandom, ShaderType.WindFractal)) {
            return Look.Kind.PLANT;
        }
        // Of the others only what is about as large as a block, or part of a tree: no pebbles or mushrooms.
        if (type.getMaterial() != BlockMaterial.Solid) {
            return Look.Kind.AIR;
        }
        return has(id, UPRIGHT) ? Look.Kind.POST : has(id, SHAPED) ? Look.Kind.CUBE : Look.Kind.AIR;
    }

    private Look look(BlockType type) {
        Look.Kind kind = type == null ? Look.Kind.AIR : kindOf(type);
        if (kind == Look.Kind.AIR) {
            return Look.AIR;
        }
        Look look = new Look(kind);
        Color[][] tint = {type.getTintWest(), type.getTintEast(), type.getTintDown(), type.getTintUp(), type.getTintNorth(), type.getTintSouth()};
        int[] biome = {type.getBiomeTintWest(), type.getBiomeTintEast(), type.getBiomeTintDown(), type.getBiomeTintUp(),
            type.getBiomeTintNorth(), type.getBiomeTintSouth()};
        float[] mask = textures.mean(type.getTextureSideMask());
        for (int f = 0; f < Look.FACES; f++) {
            Look.Face face = look.face[f] = new Look.Face();
            float[] mean = textureOf(type, f);
            int from = f;
            face.rgb = mean != null ? mean : rgb(type.getTextureComputedColor(), face.rgb);
            if (mask != null && f != Look.UP && f != Look.DOWN) {
                face.mask = mask;
                face.over = mask[3];
                from = Look.UP; // the mask is what hangs over the side, such as grass
            }
            Color[] tints = tint[from];
            face.tint = rgb(tints == null || tints.length == 0 ? null : tints[0], face.tint);
            face.biome = Math.clamp(biome[from] / 100f, 0f, 1f);
        }
        ColorLight light = type.getLight();
        look.shines = kind == Look.Kind.CUBE && light != null && (light.radius & 255) > 0;
        return look;
    }

    private static float[] rgb(Color color, float[] otherwise) {
        return color == null ? otherwise : new float[] {(color.red & 255) / 255f, (color.green & 255) / 255f, (color.blue & 255) / 255f};
    }

    /** The mean of the pictures the game chooses from. */
    private float[] textureOf(BlockType type, int f) {
        float[] sum = new float[4];
        int count = 0;
        BlockTypeTextures[] cubes = type.getTextures();
        for (int i = 0; cubes != null && i < cubes.length && type.getDrawType() != DrawType.Model; i++) {
            BlockTypeTextures t = cubes[i];
            String[] name = {t.getWest(), t.getEast(), t.getDown(), t.getUp(), t.getNorth(), t.getSouth()};
            count += add(sum, name[f]);
        }
        CustomModelTexture[] models = type.getCustomModelTexture();
        for (int i = 0; models != null && i < models.length && count == 0; i++) {
            count += add(sum, models[i].getTexture());
        }
        if (count == 0) {
            return null;
        }
        for (int i = 0; i < sum.length; i++) {
            sum[i] /= count;
        }
        return sum;
    }

    private int add(float[] sum, String name) {
        float[] mean = textures.mean(name);
        for (int i = 0; mean != null && i < sum.length; i++) {
            sum[i] += mean[i];
        }
        return mean == null ? 0 : 1;
    }

    private Look look(Fluid type) {
        if (type == null) {
            return Look.AIR;
        }
        com.hypixel.hytale.protocol.Fluid shown = type.toPacket();
        boolean lava = has(shown.shaderEffect, ShaderType.Lava), water = has(shown.shaderEffect, ShaderType.Water);
        if (!lava && !water) {
            return Look.AIR;
        }
        Look look = new Look(lava ? Look.Kind.LAVA : Look.Kind.WATER);
        Look.Face face = new Look.Face();
        float[] mean = shown.cubeTextures == null || shown.cubeTextures.length == 0 ? null : textures.mean(shown.cubeTextures[0].top);
        face.rgb = mean != null ? mean : lava ? new float[] {0.9f, 0.45f, 0.1f} : new float[] {0.2f, 0.4f, 0.7f};
        face.biome = water ? 1 : 0;
        look.face[Look.UP] = face;
        look.shines = lava;
        return look;
    }
}
