package mcunreal.door;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;
import net.minecraft.core.component.DataComponentPatch;
import net.minecraft.network.RegistryFriendlyByteBuf;

/** Where the parts of an item are written to the network and read from it (HiddenParts). Not every loader has the same class here: without it only such values of mods are missing. */
@Mixin(targets = "net.minecraft.core.component.DataComponentPatch$3")
abstract class PartsDoor {
	@ModifyVariable(method = "encode(Lnet/minecraft/network/RegistryFriendlyByteBuf;Lnet/minecraft/core/component/DataComponentPatch;)V", at = @At("HEAD"), argsOnly = true, require = 0, remap = false)
	private DataComponentPatch mcunreal$hide(DataComponentPatch p, RegistryFriendlyByteBuf to) { return mcunreal.HiddenParts.hide(to, p); }
	@Inject(method = "decode(Lnet/minecraft/network/RegistryFriendlyByteBuf;)Lnet/minecraft/core/component/DataComponentPatch;", at = @At("RETURN"), cancellable = true, require = 0, remap = false)
	private void mcunreal$show(RegistryFriendlyByteBuf from, CallbackInfoReturnable<DataComponentPatch> info) { info.setReturnValue(mcunreal.HiddenParts.show(from, info.getReturnValue())); }
}
