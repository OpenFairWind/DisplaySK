package org.openfairwind.displaysk.player;

import android.content.Intent;
import android.os.Bundle;
import org.qtproject.qt.android.bindings.QtActivity;

/* Android recreates the activity for a change that configChanges cannot name, such as a new system theme.
 * Qt 6.8 cannot go on in a second activity of the same process: QtActivityBase.onCreate() starts the app
 * again, without its arguments, or, while the native part is only starting, does nothing and leaves an
 * empty window. So always start again here, before Qt sees it, with the same arguments. */
public class PlayerActivity extends QtActivity
{
    private static boolean s_created = false;     // one per process

    @Override
    public void onCreate(Bundle savedInstanceState)
    {
        if (s_created) {
            Intent again = Intent.makeRestartActivityTask(getComponentName());
            Intent first = getIntent();
            if (first != null && first.getExtras() != null) again.putExtras(first.getExtras());
            startActivity(again);
            Runtime.getRuntime().exit(0);
        }
        s_created = true;
        super.onCreate(savedInstanceState);
    }
}
