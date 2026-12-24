package horizon.ahead;

import com.hypixel.hytale.server.core.asset.common.CommonAsset;
import com.hypixel.hytale.server.core.asset.common.CommonAssetRegistry;
import java.awt.image.BufferedImage;
import java.io.ByteArrayInputStream;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.TimeUnit;
import javax.imageio.ImageIO;

/** The mean color of the textures of the game, read from the assets the server has loaded. */
final class Textures {
    /** Red, green and blue of what is visible, and the visible share of the picture. From 0 to 1. */
    private final Map<String, float[]> known = new HashMap<>();

    /** Null when there is no such picture. */
    synchronized float[] mean(String name) {
        return name == null || name.isEmpty() ? null : known.computeIfAbsent(name, Textures::read);
    }

    private static float[] read(String name) {
        CommonAsset asset = CommonAssetRegistry.getByName(name);
        if (asset == null) {
            asset = CommonAssetRegistry.getByName("BlockTextures/" + name);
        }
        if (asset == null) {
            return null;
        }
        try {
            BufferedImage image = ImageIO.read(new ByteArrayInputStream(asset.getBlob().get(20, TimeUnit.SECONDS)));
            return image == null ? null : mean(image);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return null;
        } catch (Exception e) { // without a picture the game's own mean color is used
            return null;
        }
    }

    static float[] mean(BufferedImage image) {
        double[] sum = new double[4];
        for (int y = 0; y < image.getHeight(); y++) {
            for (int x = 0; x < image.getWidth(); x++) {
                int argb = image.getRGB(x, y);
                double alpha = (argb >>> 24) / 255.0;
                for (int i = 0; i < 3; i++) {
                    sum[i] += (argb >> (16 - 8 * i) & 255) / 255.0 * alpha;
                }
                sum[3] += alpha;
            }
        }
        double seen = Math.max(sum[3], 1e-6);
        return new float[] {(float) (sum[0] / seen), (float) (sum[1] / seen), (float) (sum[2] / seen),
            (float) (sum[3] / (image.getWidth() * image.getHeight()))};
    }
}
