package mcunreal.shadow.door;

import mcunreal.shadow.Extras;
import net.minecraft.client.multiplayer.ClientPacketListener;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Sounds that the server sends: MCUnreal hears these itself. */
@Mixin(ClientPacketListener.class)
abstract class ServerSoundDoor {
	@Inject(method = { "handleSoundEvent", "handleSoundEntityEvent" }, at = @At("HEAD")) private void mcunreal$begins(CallbackInfo info) { Extras.fromServer = net.minecraft.client.Minecraft.getInstance().isSameThread(); }
	@Inject(method = { "handleSoundEvent", "handleSoundEntityEvent" }, at = @At("RETURN")) private void mcunreal$ends(CallbackInfo info) { Extras.fromServer = false; }
}
