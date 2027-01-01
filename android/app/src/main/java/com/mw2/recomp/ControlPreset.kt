package com.mw2.recomp

/**
 * The layouts the editor puts the on-screen pad into with one tap
 * ([ControlLayout.place]): a place and a size for each control. What a control
 * does, how bright it is and whether it is shown stay the player's.
 * Places are shares of the screen and sizes are in dp, as a layout's;
 * ControlPresetTest has the screens they are kept apart on.
 */
enum class ControlPreset(internal val spots: Map<String, Spot>) {
    /** Where every control starts ([ControlLayout.defaults]). */
    DEFAULT(ControlLayout.defaults().spots()),

    /** Smaller controls nearer the edges, for a small screen: more of the picture is free. */
    COMPACT(
        mapOf(
            "look" to Spot(0.75f, 0.5f, 560f),
            "stick" to Spot(0.11f, 0.78f, 120f),
            "right_stick" to Spot(0.70f, 0.76f, 115f),
            "dpad" to Spot(0.085f, 0.36f, 96f),
            "a" to Spot(0.893f, 0.86f, 50f),
            "b" to Spot(0.953f, 0.70f, 50f),
            "x" to Spot(0.833f, 0.70f, 50f),
            "y" to Spot(0.893f, 0.54f, 50f),
            "rt" to Spot(0.935f, 0.13f, 72f),
            "lt" to Spot(0.060f, 0.11f, 66f),
            "rb" to Spot(0.835f, 0.10f, 48f),
            "lb" to Spot(0.165f, 0.10f, 48f),
            "l3" to Spot(0.235f, 0.90f, 46f),
            "r3" to Spot(0.80f, 0.91f, 46f),
            "start" to Spot(0.57f, 0.07f, 40f),
            "back" to Spot(0.43f, 0.07f, 40f),
            "talk" to Spot(0.50f, 0.07f, 40f),
        ),
    ),

    /**
     * For four fingers: aim, fire, jump (A) and crouch (B) along the top for
     * the index fingers, so that the thumbs stay on the stick and the look
     * area; what is pressed less is down the right edge.
     */
    CLAW(
        mapOf(
            "look" to Spot(0.75f, 0.5f, 560f),
            "stick" to Spot(0.15f, 0.77f, 140f),
            "right_stick" to Spot(0.72f, 0.72f, 130f),
            "dpad" to Spot(0.095f, 0.42f, 104f),
            "lt" to Spot(0.07f, 0.14f, 80f),
            "lb" to Spot(0.185f, 0.11f, 54f),
            "rt" to Spot(0.93f, 0.14f, 84f),
            "a" to Spot(0.81f, 0.13f, 58f),
            "b" to Spot(0.71f, 0.11f, 58f),
            "y" to Spot(0.945f, 0.42f, 54f),
            "x" to Spot(0.945f, 0.62f, 54f),
            "r3" to Spot(0.945f, 0.83f, 54f),
            "rb" to Spot(0.85f, 0.42f, 54f),
            "l3" to Spot(0.30f, 0.88f, 50f),
            "start" to Spot(0.57f, 0.07f, 40f),
            "back" to Spot(0.43f, 0.07f, 40f),
            "talk" to Spot(0.50f, 0.07f, 40f),
        ),
    );

    internal class Spot(val x: Float, val y: Float, val sizeDp: Float)
}
