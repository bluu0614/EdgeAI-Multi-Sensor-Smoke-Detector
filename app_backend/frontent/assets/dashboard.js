function setText(id, value) {
    const element = document.getElementById(id);
    if (element) {
        element.textContent = value ?? "N/A";
    }
}

function formatValue(value, unit = "") {
    if (value === null || value === undefined || value === "") {
        return "N/A";
    }

    return `${value}${unit}`;
}

// Handles JSON booleans as well as numeric 0/1 values.
function isTruthyReading(value) {
    return value === true || value === 1 || value === "1" ||
        value === "true" || value === "True";
}

function updateClassification(classification) {
    const card = document.getElementById("classificationCard");
    const description = document.getElementById("classificationDescription");
    const state = document.getElementById("classificationState");

    if (!card) return;

    const value = String(classification ?? "Unknown").trim();
    const normalized = value.toLowerCase();

    card.classList.remove(
        "classification-safe",
        "classification-warning",
        "classification-danger",
        "classification-unknown"
    );

    let statusClass = "classification-unknown";
    let supportingText = "Detector classification received.";
    let stateText = "Classification received";

    if (/(safe|normal|clear)/.test(normalized)) {
        statusClass = "classification-safe";
        supportingText = "No abnormal condition indicated by the current classification.";
        stateText = "Normal condition";
    } else if (/(warning|suspicious|caution|elevated)/.test(normalized)) {
        statusClass = "classification-warning";
        supportingText = "The detector has identified a condition that may require attention.";
        stateText = "Attention recommended";
    } else if (/(danger|critical|fire|smoke|hazard|emergency)/.test(normalized)) {
        statusClass = "classification-danger";
        supportingText = "The detector has identified a potentially hazardous condition.";
        stateText = "Potential hazard";
    } else if (!value || normalized === "unknown" || normalized === "loading...") {
        supportingText = "Waiting for a valid detector classification.";
        stateText = "Awaiting data";
    }

    card.classList.add(statusClass);
    setText("classification", value || "Unknown");

    if (description) description.textContent = supportingText;
    if (state) state.textContent = stateText;
}

function updateAlarm(alarmValue) {
    const active = isTruthyReading(alarmValue);
    const card = document.getElementById("alarmCard");

    setText("alarm", active ? "Active" : "Inactive");
    setText(
        "alarmDescription",
        active
            ? "The detector alarm is currently triggered."
            : "The detector alarm is not currently triggered."
    );

    if (card) {
        card.classList.toggle("alarm-active", active);
        card.classList.toggle("alarm-inactive", !active);
    }
}

function updateLastReceived(timestampValue) {
    const lastUpdated = document.getElementById("lastUpdated");
    if (!lastUpdated) return;

    if (!timestampValue) {
        lastUpdated.textContent = "Last received update: Timestamp unavailable";
        return;
    }

    // SQLite CURRENT_TIMESTAMP is UTC and has no timezone suffix.
    const timestampText = String(timestampValue);
    const isoTimestamp = timestampText.includes("T")
        ? timestampText
        : timestampText.replace(" ", "T");

    const timestamp = Date.parse(
        /(?:Z|[+-]\d{2}:\d{2})$/.test(isoTimestamp)
            ? isoTimestamp
            : `${isoTimestamp}Z`
    );

    if (Number.isFinite(timestamp)) {
        lastUpdated.textContent =
            "Last received update: " + new Date(timestamp).toLocaleString();
    } else {
        lastUpdated.textContent = "Last received update: Timestamp unavailable";
    }
}

function getLatestReading() {
    console.log("Getting latest readings...");

    fetch("/api/latest")
        .then(response => {
            if (!response.ok) {
                throw new Error("Could not retrieve latest reading.");
            }

            return response.json();
        })
        .then(data => {
            console.log("Received:", data);

            if (data.message) {
                console.log(data.message);
                return;
            }

            // Main environmental readings
            setText("smoke", formatValue(data.smoke));
            setText("temperature", formatValue(data.temperature, " °C"));
            setText("co", formatValue(data.co, " ppm"));
            setText("humidity", formatValue(data.humidity, " %"));

            // Expandable device readings
            setText("battery", formatValue(data.battery, " %"));
            setText("batt_temp", formatValue(data.batt_temp, " °C"));
            setText("batt_volt", formatValue(data.batt_volt, " V"));
            setText("batt_curr", formatValue(data.batt_curr, " mA"));

            setText(
                "USB_conn",
                isTruthyReading(data.USB_conn)
                    ? "USB connected"
                    : "Not connected"
            );

            // Status indicators
            updateAlarm(data.alarm);
            updateClassification(data.classification);

            // Last received timestamp
            updateLastReceived(data.timestamp);
        })
        .catch(error => {
            console.error("Error getting latest reading:", error);
        });
}

// Get the first reading immediately, then refresh every 10 seconds.
getLatestReading();
setInterval(getLatestReading, 10000);
