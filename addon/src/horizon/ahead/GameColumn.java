package horizon.ahead;

import com.hypixel.hytale.component.Holder;
import com.hypixel.hytale.server.core.universe.world.chunk.section.FluidSection;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedBlockChunk;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedChunk;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedChunkSection;

/** A chunk straight from the generator of the game. It never becomes part of the world. */
final class GameColumn implements Column {
    private final GeneratedBlockChunk blocks;
    private final GeneratedChunkSection[] section = new GeneratedChunkSection[HEIGHT / SIDE];
    private final FluidSection[] fluid = new FluidSection[HEIGHT / SIDE];
    private final Looks looks;

    GameColumn(GeneratedChunk chunk, Looks looks) {
        this.looks = looks;
        blocks = chunk.getBlockChunk();
        Holder[] sections = chunk.getSections();
        for (int i = 0; i < section.length; i++) {
            GeneratedChunkSection s = blocks.getSection(i * SIDE); // by height, unlike the list of sections
            section[i] = s == null || s.isSolidAir() ? null : s;
            Holder holder = sections == null || i >= sections.length ? null : sections[i];
            FluidSection f = holder == null ? null : (FluidSection) holder.getComponent(FluidSection.getComponentType());
            fluid[i] = f == null || f.isEmpty() ? null : f;
        }
    }

    @Override
    public boolean empty(int y) {
        return section[y / SIDE] == null && fluid[y / SIDE] == null;
    }

    @Override
    public Look at(int x, int y, int z) {
        GeneratedChunkSection s = section[y / SIDE];
        Look look = s == null ? Look.AIR : looks.ofBlock(s.getBlock(x, y % SIDE, z));
        if (look.kind == Look.Kind.CUBE) {
            return look;
        }
        FluidSection f = fluid[y / SIDE];
        Look wet = f == null ? Look.AIR : looks.ofFluid(f.getFluidId(x, y % SIDE, z));
        return wet == Look.AIR ? look : wet;
    }

    @Override
    public int waterTint(int x, int y, int z) {
        return looks.waterOf(blocks.getEnvironment(x, y, z));
    }

    @Override
    public int tint(int x, int z) {
        return blocks.getTint(x, z);
    }
}
