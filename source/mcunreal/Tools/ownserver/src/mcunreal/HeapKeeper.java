package mcunreal;

import java.lang.management.*;
import javax.management.ObjectName;

/**
 * Keeps the memory of the world server small. ZGC fills whatever it may have before it cleans up (5 GB for a world that needs 1.5), so its soft limit follows what is really in use:
 * what was left after the last cleaning, and half of that again to work in. Memory above it goes back to Windows after ZUncommitDelay. The hard limit (-Xmx) stays: a sudden need is met at once.
 */
final class HeapKeeper {
	private static final long MB = 1024 * 1024;

	static void start() {
		if (!Boolean.getBoolean("mcunreal.keepheap")) return;
		Thread t = new Thread(HeapKeeper::run, "Heap Keeper"); t.setDaemon(true); t.setPriority(Thread.MIN_PRIORITY); t.start();
	}

	private static void run() {
		try {
			var server = ManagementFactory.getPlatformMBeanServer(); var hot = new ObjectName("com.sun.management:type=HotSpotDiagnostic"); long max = Runtime.getRuntime().maxMemory(), now = 0, told = 0;
			while (true) {
				Thread.sleep(4000); long live = 0;
				for (MemoryPoolMXBean p : ManagementFactory.getMemoryPoolMXBeans()) if (p.getType() == MemoryType.HEAP && p.getCollectionUsage() != null) live += p.getCollectionUsage().getUsed();
				long used = ManagementFactory.getMemoryMXBean().getHeapMemoryUsage().getUsed(); if (live <= 0) live = used;
				long want = Math.min(max, Math.max(768 * MB, live + live / 2 + 384 * MB)); // never so tight that it cleans all the time
				if (Math.abs(want - now) < now / 12) continue; now = want;
				server.invoke(hot, "setVMOption", new Object[] { "SoftMaxHeapSize", Long.toString(want) }, new String[] { "java.lang.String", "java.lang.String" });
				if (System.currentTimeMillis() - told > 60000) { told = System.currentTimeMillis(); OwnServer.LOGGER.info("Memory: {} MB in use after the last cleaning, {} MB now, works with {} of {} MB", live / MB, used / MB, want / MB, max / MB); }
			}
		} catch (Throwable e) { OwnServer.LOGGER.warn("The heap keeper stopped", e); }
	}
}
