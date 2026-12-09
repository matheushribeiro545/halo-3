package io.github.summers_aaron.halo3;

import android.app.Service;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Message;
import android.os.Messenger;
import android.os.Process;
import android.os.RemoteException;
import android.system.ErrnoException;
import java.io.IOException;

// Runs a single shader-prewarm chunk in its own :prewarm process so the OS reclaims
// driver compiler arenas (e.g. Adreno 740 qglc) completely when the process exits.
public final class PrewarmService extends Service {
    static final int MSG_RUN_CHUNK = 1;
    static final int MSG_CANCEL = 2;
    static final int MSG_EXIT = 3;
    static final int MSG_PROGRESS = 4;
    static final int MSG_DONE = 5;

    static final String KEY_PACK = "pack";
    static final String KEY_DATA = "data";
    static final String KEY_CONTENT = "content";
    static final String KEY_STAMP = "stamp";
    static final String KEY_CHUNK_BEGIN = "chunkBegin";
    static final String KEY_CHUNK_SIZE = "chunkSize";
    static final String KEY_PRIOR_BUILT = "priorBuilt";
    static final String KEY_PRIOR_FAILURES = "priorFailures";
    static final String KEY_VULKAN_ENV = "vulkanEnv";
    static final String KEY_STATUS = "status";
    static final String KEY_NEXT_BEGIN = "nextBegin";
    static final String KEY_TOTAL = "total";
    static final String KEY_BUILT = "built";
    static final String KEY_FAILURES = "failures";
    static final String KEY_ERROR = "error";
    static final String KEY_CANCELED = "canceled";

    private HandlerThread ipcThread;
    private Handler ipcHandler;
    private Messenger messenger;
    private volatile boolean canceled;

    @Override
    public void onCreate() {
        super.onCreate();
        ipcThread = new HandlerThread("halo3-prewarm-ipc");
        ipcThread.start();
        ipcHandler = new Handler(ipcThread.getLooper(), msg -> {
            if (msg.what == MSG_RUN_CHUNK) {
                final Bundle args = new Bundle(msg.getData());
                final Messenger reply = msg.replyTo;
                canceled = false;
                Thread worker = new Thread(() -> runChunk(args, reply), "halo3-prewarm-chunk");
                worker.start();
                return true;
            }
            if (msg.what == MSG_CANCEL) {
                canceled = true;
                return true;
            }
            if (msg.what == MSG_EXIT) {
                stopSelf();
                Process.killProcess(Process.myPid());
                return true;
            }
            return false;
        });
        messenger = new Messenger(ipcHandler);
    }

    @Override
    public IBinder onBind(Intent intent) {
        return messenger.getBinder();
    }

    @Override
    public boolean onUnbind(Intent intent) {
        canceled = true;
        if (ipcHandler != null) {
            ipcHandler.postDelayed(() -> {
                stopSelf();
                Process.killProcess(Process.myPid());
            }, 150);
        }
        return false;
    }

    private void runChunk(Bundle args, Messenger reply) {
        int status = 0;
        int[] out = new int[4];
        String error = null;
        try {
            // Every chunk: a reused :prewarm process must follow the launcher's current driver selection.
            VulkanDrivers.applyEnv(args.getStringArray(KEY_VULKAN_ENV));
            System.loadLibrary("halo3");
            String pack = args.getString(KEY_PACK);
            String data = args.getString(KEY_DATA);
            String content = args.getString(KEY_CONTENT);
            long stamp = args.getLong(KEY_STAMP);
            int chunkBegin = args.getInt(KEY_CHUNK_BEGIN);
            int chunkSize = args.getInt(KEY_CHUNK_SIZE);
            int priorBuilt = args.getInt(KEY_PRIOR_BUILT);
            int priorFailures = args.getInt(KEY_PRIOR_FAILURES);
            status = PipelinePrewarm.compileChunk(
                    getAssets(), pack, data, content, stamp,
                    chunkBegin, chunkSize, priorBuilt, priorFailures, out,
                    (done, total) -> {
                        if (canceled) return false;
                        if (reply != null) {
                            try {
                                reply.send(Message.obtain(null, MSG_PROGRESS, done, total));
                            } catch (RemoteException e) {
                                canceled = true;
                                return false;
                            }
                        }
                        return true;
                    });
        } catch (IOException e) {
            error = e.getLocalizedMessage();
            if (error == null || error.isEmpty()) error = "Could not prepare graphics for this device.";
        } catch (UnsatisfiedLinkError e) {
            error = "Could not load the graphics compiler.";
        } catch (ErrnoException e) {
            error = "Could not select the Vulkan driver.";
        } catch (RuntimeException e) {
            error = e.getLocalizedMessage();
            if (error == null || error.isEmpty()) error = "Unexpected graphics compiler error.";
        }
        if (reply != null) {
            Message doneMsg = Message.obtain(null, MSG_DONE);
            Bundle res = new Bundle();
            res.putInt(KEY_STATUS, status);
            res.putInt(KEY_NEXT_BEGIN, out[0]);
            res.putInt(KEY_TOTAL, out[1]);
            res.putInt(KEY_BUILT, out[2]);
            res.putInt(KEY_FAILURES, out[3]);
            res.putBoolean(KEY_CANCELED, canceled);
            if (error != null) res.putString(KEY_ERROR, error);
            doneMsg.setData(res);
            try {
                reply.send(doneMsg);
            } catch (RemoteException ignored) {}
        }
    }
}
