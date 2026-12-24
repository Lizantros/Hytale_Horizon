package horizon.ahead;

/** One chunk of a world as its generator made it: 32 by 32 blocks, from the bottom to the top. */
interface Column {
    int SIDE = 32, HEIGHT = 320;

    /** The look of the block, or of the water in its place. */
    Look at(int x, int y, int z);

    /** The color that plants and grass have here, red in the highest byte. */
    int tint(int x, int z);

    /** Whether there is nothing at all in the 32 blocks from y on. */
    boolean empty(int y);

    /** The color that the place gives its water, like that of tint. */
    int waterTint(int x, int y, int z);
}
