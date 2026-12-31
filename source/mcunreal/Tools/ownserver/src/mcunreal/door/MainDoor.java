package mcunreal.door;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** The place where a mod loader has loaded its mods and Minecraft's server is about to read its settings: from here on our own start goes on. Only when the game has asked for it. */
@Mixin(targets = "net.minecraft.server.Main")
abstract class MainDoor {
	@Inject(method = "main", at = @At(value = "NEW", target = "net/minecraft/server/dedicated/DedicatedServerSettings"), cancellable = true, remap = false)
	private static void mcunreal$open(String[] args, CallbackInfo info) { if (System.getProperty("mcunreal.loader") == null) return; info.cancel(); mcunreal.OwnStart.run(System.getProperty("mcunreal.args", "").split(" "), false); }
}
