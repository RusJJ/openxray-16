package net.rusjj.oxr16;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.util.DisplayMetrics;
import android.view.View;
import android.view.Window;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.ListView;
import android.widget.TextView;


final class LauncherPanel extends Dialog {
    final ListView list;
    final Button back;
    private final TextView subtitle;

    LauncherPanel(Activity activity, int title) {
        super(activity);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        setContentView(R.layout.launcher_picker);
        getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        setCanceledOnTouchOutside(true);
        TextView heading = findViewById(R.id.picker_title);
        heading.setText(title);
        subtitle = findViewById(R.id.picker_path);
        list = findViewById(R.id.picker_list);
        back = findViewById(R.id.picker_back);
        back.setText(android.R.string.cancel);
        back.setOnClickListener(v -> cancel());
    }

    void setSubtitle(CharSequence text) {
        subtitle.setText(text);
        subtitle.setVisibility(View.VISIBLE);
    }

    void setPath(String path) {
        subtitle.setSingleLine(true);
        subtitle.setEllipsize(android.text.TextUtils.TruncateAt.MIDDLE);
        subtitle.setTextDirection(View.TEXT_DIRECTION_LTR);
        setSubtitle(path);
    }

    void setItems(int layout, CharSequence[] items) {
        list.setAdapter(new ArrayAdapter<>(getContext(), layout, items));
    }

    void setMessage(int message) {
        list.setVisibility(View.GONE);
        findViewById(R.id.picker_body).setVisibility(View.VISIBLE);
        TextView body = findViewById(R.id.picker_message);
        body.setText(message);
    }

    void setAction(int label, Runnable action) {
        Button button = findViewById(R.id.picker_use);
        button.setText(label);
        button.setVisibility(View.VISIBLE);
        button.setOnClickListener(v -> action.run());
    }

    @Override public void show() {
        // Measure wrapped rows and translated buttons together. Only the body
        // scrolls when the window is short, leaving the actions accessible.
        DisplayMetrics metrics = getContext().getResources().getDisplayMetrics();
        int width = Math.min((int)(metrics.widthPixels * 0.92f), Math.round(520 * metrics.density));
        int maxHeight = Math.min(metrics.heightPixels - Math.round(16 * metrics.density),
                                 Math.round(580 * metrics.density));
        View panel = findViewById(R.id.picker_panel);
        panel.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                      View.MeasureSpec.makeMeasureSpec(maxHeight, View.MeasureSpec.AT_MOST));
        getWindow().setLayout(width, panel.getMeasuredHeight());
        super.show();
    }
}
