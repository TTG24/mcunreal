package mcunreal.shadow.door;

import net.minecraft.client.multiplayer.LevelLoadTracker;
import org.spongepowered.asm.mixin.*;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Minecraft lets nobody into a world before the ground is drawn. Here none is ever drawn. */
@Mixin(LevelLoadTracker.class)
abstract class LoadDoor {
	@Shadow public abstract Runnable getPlayerCompiledSectionCallback();
	@Inject(method = "tickClientLoad", at = @At("HEAD")) private void mcunreal$ready(CallbackInfo info) { if (mcunreal.shadow.Shadow.on()) { Runnable r = this.getPlayerCompiledSectionCallback(); if (r != null) r.run(); } }
}
