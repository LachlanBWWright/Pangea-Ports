package io.jor.mightymike;

import io.jor.pangea.PangeaGameActivity;

public class GameActivity extends PangeaGameActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "MightyMike" };
    }
}
