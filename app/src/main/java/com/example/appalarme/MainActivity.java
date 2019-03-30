package com.example.appalarme;

import android.graphics.Color;
import android.os.Bundle;
import android.support.v7.app.AppCompatActivity;
import android.util.Log;
import android.widget.ArrayAdapter;
import android.widget.ListAdapter;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;

import com.google.firebase.auth.FirebaseAuth;
import com.google.firebase.database.DataSnapshot;
import com.google.firebase.database.DatabaseError;
import com.google.firebase.database.DatabaseReference;
import com.google.firebase.database.FirebaseDatabase;
import com.google.firebase.database.ValueEventListener;

import java.util.ArrayList;

public class MainActivity extends AppCompatActivity {

    private static final String TAG = MainActivity.class.getSimpleName();
    private DatabaseReference mFirebaseDatabase;
    private FirebaseDatabase mFirebaseInstance;
    private FirebaseAuth mAuth;
    private FirebaseAuth.AuthStateListener mAuthListener;
    private TextView txtAlarme, txtSensor;
    private ListView mListView;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);

        txtAlarme = findViewById(R.id.AlarmePorta);
        txtSensor = findViewById(R.id.SensorPorta);
        mListView = findViewById(R.id.listview);

        mFirebaseInstance = FirebaseDatabase.getInstance();

        mFirebaseDatabase = mFirebaseInstance.getReference();

        // app_title change listener
        mFirebaseInstance.getReference("AlarmePorta").addValueEventListener(new ValueEventListener() {
            @Override
            public void onDataChange(DataSnapshot dataSnapshot) {

                Log.d(TAG, dataSnapshot.getKey() + ": " + dataSnapshot.getValue());

                Object data = dataSnapshot.getValue();
                txtAlarme.setText(data.toString());
                if (data.toString().equalsIgnoreCase("true")) {
                    txtAlarme.setTextColor(Color.RED);
                    toastMessage("Alarme: " + data.toString());
                } else {
                    txtAlarme.setTextColor(Color.BLACK);
                }


                //showData(dataSnapshot);
            }

            @Override
            public void onCancelled(DatabaseError error) {
                // Failed to read value
                Log.e(TAG, "Failed to read AlarmePorta value.", error.toException());
                toastMessage("Erro ao ler valor");
                txtAlarme.setText("???");
                txtAlarme.setTextColor(Color.GRAY);
            }
        });

        mFirebaseInstance.getReference("SensorPorta").addValueEventListener(new ValueEventListener() {
            @Override
            public void onDataChange(DataSnapshot dataSnapshot) {

                Log.d(TAG, dataSnapshot.getKey() + ": " + dataSnapshot.getValue());

                Object data = dataSnapshot.getValue();
                txtSensor.setText(data.toString());
                if (data.toString().equalsIgnoreCase("true")) {
                    txtSensor.setTextColor(Color.RED);
                    toastMessage("SensorPorta: " + data.toString());
                } else {
                    txtSensor.setTextColor(Color.BLACK);
                }


                //showData(dataSnapshot);
            }

            @Override
            public void onCancelled(DatabaseError error) {
                // Failed to read value
                Log.e(TAG, "Failed to read SensorPorta value.", error.toException());
                toastMessage("Erro ao ler valor");
                txtSensor.setText("???");
                txtSensor.setTextColor(Color.GRAY);
            }
        });

    }

    private void showData(DataSnapshot dataSnapshot) {

        ArrayList<String> array = new ArrayList<>();

        for (DataSnapshot ds : dataSnapshot.getChildren()) {

            //display all the information
            Log.d(TAG, "showData: " + ds.getKey());

            array.add(ds.getKey());

        }
        ListAdapter adapter = new ArrayAdapter(this, android.R.layout.simple_list_item_1, array);
        mListView.setAdapter(adapter);

    }

    /**
     * customizable toast
     *
     * @param message
     */
    private void toastMessage(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }
}
