// Service of the app of Discord for the activity of the player. It's the one its Social SDK uses, and takes the
// same messages as the socket of the program for computers. Needs no account nor permission. See discord_link.cpp.
package xyz.catui.app;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import android.util.Log;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class DiscordLink {
    private static final String NAME = "com.discord.socialsdk.rpc.IDiscordRpc";
    private static final String SERVICE = NAME + "Service", CONNECTION = NAME + "Connection", CALLBACK = NAME + "Callback";
    private static final String VERSION = "1";

    private final Context context;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();  // The calls wait for the other app.
    private Session session;  // Guarded by this.

    DiscordLink(Context context) { this.context = context; }

    // As UTF-8. The strings of JNI are another encoding, which changes emojis.
    static native void heard(byte[] message);
    static native void closed();

    synchronized boolean open(long application) {
        close();
        final Intent to = new Intent(SERVICE).setPackage("com.discord");
        if (context.getPackageManager().resolveService(to, 0) == null) return false;
        final Session made = new Session(application);
        try {
            if (!context.bindService(to, made, Context.BIND_AUTO_CREATE)) {
                context.unbindService(made);
                return false;
            }
        } catch (SecurityException e) {
            return false;
        }
        session = made;
        return true;
    }

    synchronized void send(byte[] message) {
        final Session to = session;
        if (to != null) worker.execute(() -> to.send(new String(message, StandardCharsets.UTF_8)));
    }

    synchronized void close() {
        if (session != null) end(session);
    }

    private synchronized void end(Session which) {
        if (session != which) return;
        session = null;
        closed();
        context.unbindService(which);
        worker.execute(which::disconnect);
    }

    private synchronized boolean current(Session which) { return session == which; }

    private final class Session extends Binder implements ServiceConnection {
        private final long application;
        private IBinder connection;  // Only used by the worker.

        Session(long application) {
            this.application = application;
            attachInterface(null, CALLBACK);
        }

        @Override
        public void onServiceConnected(ComponentName name, IBinder service) { worker.execute(() -> connect(service)); }
        @Override
        public void onServiceDisconnected(ComponentName name) { end(this); }
        @Override
        public void onBindingDied(ComponentName name) { end(this); }
        @Override
        public void onNullBinding(ComponentName name) { end(this); }

        private void connect(IBinder service) {
            if (!current(this)) return;
            final Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(SERVICE);
                data.writeLong(application);
                data.writeString(VERSION);
                data.writeStrongBinder(this);
                service.transact(1, data, reply, 0);
                reply.readException();
                connection = reply.readStrongBinder();
            } catch (RemoteException | RuntimeException e) {
                Log.w("catui", "discord: " + e);
            } finally {
                data.recycle();
                reply.recycle();
            }
            if (connection == null) end(this);
        }

        void send(String message) {
            if (!call(1, message)) end(this);
        }
        void disconnect() {
            call(2, null);
            connection = null;
        }
        private boolean call(int what, String message) {
            if (connection == null) return false;
            final Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(CONNECTION);
                if (message != null) data.writeString(message);
                connection.transact(what, data, reply, 0);
                reply.readException();
                return true;
            } catch (RemoteException | RuntimeException e) {
                return false;
            } finally {
                data.recycle();
                reply.recycle();
            }
        }

        // What Discord says: 1 is a message, 2 that it closed.
        @Override
        protected boolean onTransact(int what, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (what != 1 && what != 2) return super.onTransact(what, data, reply, flags);
            data.enforceInterface(CALLBACK);
            if (what == 1) {
                final String message = data.readString();
                if (message != null && current(this)) heard(message.getBytes(StandardCharsets.UTF_8));
            } else {
                Log.w("catui", "discord: closed " + data.readInt() + " " + data.readString());
                end(this);
            }
            if (reply != null) reply.writeNoException();
            return true;
        }
    }
}
