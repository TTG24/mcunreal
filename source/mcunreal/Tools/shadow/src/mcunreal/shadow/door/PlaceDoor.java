package mcunreal.shadow.door;

import net.minecraft.client.renderer.item.ItemStackRenderState;
import net.minecraft.client.resources.model.cuboid.ItemTransform;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

/** How a hand, a head or a frame holds it. */
@Mixin(ItemStackRenderState.LayerRenderState.class)
public interface PlaceDoor { @Accessor("itemTransform") ItemTransform mcunreal$place(); }
