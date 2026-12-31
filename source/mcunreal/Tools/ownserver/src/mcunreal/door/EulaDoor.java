package mcunreal.door;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** A world of a single player is no public server: Minecraft itself asks for no eula.txt there, NeoForge and Forge would. */
@Mixin(targets = "net.minecraft.server.Eula")
abstract class EulaDoor {
	@Inject(method = "hasAgreedToEULA", at = @At("HEAD"), cancellable = true, remap = false)
	private void mcunreal$own(CallbackInfoReturnable<Boolean> info) { if (System.getProperty("mcunreal.loader") != null) info.setReturnValue(true); }
}
