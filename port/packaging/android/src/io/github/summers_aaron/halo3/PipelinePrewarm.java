package io.github.summers_aaron.halo3;

import android.content.res.AssetManager;
import java.io.IOException;

final class PipelinePrewarm {
    static { System.loadLibrary("halo3_settings"); }

    static final class IncompatibleGpu extends IOException {
        private static final long serialVersionUID = 1;
        IncompatibleGpu(String detail) { super(detail); }
    }

    interface Progress { boolean progress(int done, int total); }
    // Zero means the published cache matches every input. A miss returns the stamp to publish.
    static synchronized native long probe(String pack, String data, String content, String apk,
            String driverDir, String driverLib) throws IOException;
    static native int compileChunk(AssetManager assets, String pack, String data, String content, long stamp,
            int chunkBegin, int chunkSize, int priorBuilt, int priorFailures, int[] out, Progress callback) throws IOException;
    private PipelinePrewarm() {}
}
