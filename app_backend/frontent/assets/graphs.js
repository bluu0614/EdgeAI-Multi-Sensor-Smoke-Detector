
// Graph elements.
const select = document.getElementById("readingSelect");
const status = document.getElementById("status");
const canvas = document.getElementById("readingChart");

const startDateTimeInput =
    document.getElementById("startDateTime");

const endDateTimeInput =
    document.getElementById("endDateTime");

const applyDateButton =
    document.getElementById("applyDateFilter");

const clearDateButton =
    document.getElementById("clearDateFilter");

const downloadButton =
    document.getElementById("downloadCSV");
    
const zoomInButton = document.getElementById("zoomIn");
const zoomOutButton = document.getElementById("zoomOut");
const resetZoomButton = document.getElementById("resetZoom");


let allReadings = [];
let chart = null;

function formatTimestampForCSV(timestamp) {
    // SQLite timestamps are UTC.
    const utcTimestamp = timestamp.replace(" ", "T") + "Z";

    const date = new Date(utcTimestamp);

    // Convert to Central Time.
    return new Intl.DateTimeFormat("en-US", {
        timeZone: "America/Chicago",
        year: "numeric",
        month: "2-digit",
        day: "2-digit",
        hour: "numeric",
        minute: "2-digit",
        second: "2-digit",
        hour12: true,
        timeZoneName: "short"
    }).format(date);
}

// Currently applied date range.
// null means no date restriction.
let appliedStartDateTime = null;
let appliedEndDateTime = null;

// Prevent overlapping requests.
let isLoading = false;


// Information about each sensor.
const readingInfo = {
    smoke:       { label: "Smoke", unit: "" },
    temperature: { label: "Temperature", unit: "\u00B0C" },
    humidity:    { label: "Humidity", unit: "%" },
    co:          { label: "CO", unit: "ppm" },
    battery:     { label: "Battery", unit: "%" },
    batt_temp:   { label: "Battery Temperature", unit: "\u00B0C" },
    batt_volt:   { label: "Battery Voltage", unit: "V" },
    batt_curr:   { label: "Battery Current", unit: "mA" },
    alarm:       { label: "Alarm", unit: "" },
    USB_conn:    { label: "USB Connection", unit: "" }
};


// Convert SQLite timestamps into JavaScript timestamps.
// SQLite CURRENT_TIMESTAMP is stored in UTC.
function parseTimestamp(timestamp) {

    if (!timestamp) {
        return NaN;
    }

    let normalized = String(timestamp).replace(" ", "T");

    // Add Z if the timestamp doesn't already specify a timezone.
    if (!/(Z|[+-]\d{2}:\d{2})$/i.test(normalized)) {
        normalized += "Z";
    }

    return Date.parse(normalized);
}


// Convert a datetime-local value into a timestamp.
// datetime-local is interpreted in the browser's local timezone.
function getDateTimeTimestamp(dateTimeString) {

    if (!dateTimeString) {
        return NaN;
    }

    return new Date(dateTimeString).getTime();
}


// Return readings inside the selected date/time range.
function getFilteredReadings() {

    // No active filter: return everything.
    if (!appliedStartDateTime || !appliedEndDateTime) {
        return allReadings;
    }

    const startTime =
        getDateTimeTimestamp(appliedStartDateTime);

    const endTime =
        getDateTimeTimestamp(appliedEndDateTime);

    // Include the entire selected ending minute.
    const endExclusive = endTime + 60 * 1000;

    return allReadings.filter(row => {

        const timestamp = parseTimestamp(row.timestamp);

        return (
            Number.isFinite(timestamp) &&
            timestamp >= startTime &&
            timestamp < endExclusive
        );

    });
}


// Apply the selected date/time range.
function applyDateFilter() {

    const startDateTime = startDateTimeInput.value;
    const endDateTime = endDateTimeInput.value;

    if (!startDateTime || !endDateTime) {

        alert("Please select both a start and end date/time.");

        return;
    }

    const startTime =
        getDateTimeTimestamp(startDateTime);

    const endTime =
        getDateTimeTimestamp(endDateTime);

    if (
        !Number.isFinite(startTime) ||
        !Number.isFinite(endTime)
    ) {
        alert("Please select valid dates and times.");
        return;
    }

    if (startTime > endTime) {

        alert("The start date/time must be before the end date/time.");

        return;
    }

    appliedStartDateTime = startDateTime;
    appliedEndDateTime = endDateTime;
    
    if (chart && typeof chart.resetZoom === "function") {
    chart.resetZoom();
}

updateChart();
}


// Remove the date/time filter.
function clearDateFilter() {

    startDateTimeInput.value = "";
    endDateTimeInput.value = "";

    appliedStartDateTime = null;
    appliedEndDateTime = null;

    updateChart();
}


// Load all historical readings.
async function loadReadings() {

    if (isLoading) {
        return;
    }

    isLoading = true;

    try {

        const response = await fetch("/api/readings", {
            method: "GET",
            credentials: "same-origin",
            cache: "no-store"
        });

        if (response.status === 401) {

            status.textContent =
                "Your session expired. Please log in again.";

            return;
        }

        if (!response.ok) {
            throw new Error(
                `Could not retrieve readings. HTTP ${response.status}`
            );
        }

        allReadings = await response.json();

        console.log("Received readings:", allReadings);
        
        updateChart();
        updateLastUpdated();

    } catch (error) {

        console.error("Error loading readings:", error);

        status.textContent =
            "Could not load readings. Check the server connection.";

    } finally {

        isLoading = false;

    }
}


// Convert filtered readings into Chart.js points.
function getPoints() {

    const selected = select.value;

    return getFilteredReadings()

        .filter(row =>
            row[selected] !== null &&
            row[selected] !== undefined
        )

        .map(row => ({

            x: parseTimestamp(row.timestamp),
            y: Number(row[selected])

        }))

        .filter(point =>
            Number.isFinite(point.x) &&
            Number.isFinite(point.y)
        );
}


// Create or update the graph.
function updateChart() {

    const selected = select.value;
    const info = readingInfo[selected];

    const points = getPoints();


    // Display current filter information.
    if (allReadings.length === 0) {

        status.textContent =
            "No readings have been recorded yet.";

    } else if (points.length === 0) {

        status.textContent =
            "No readings found for the selected sensor and date range.";

    } else {

        const dateDescription =
            appliedStartDateTime && appliedEndDateTime
                ? ` from ${new Date(appliedStartDateTime).toLocaleString()} to ${new Date(appliedEndDateTime).toLocaleString()}`
                : "";

        status.textContent =
            `Showing ${points.length} datapoints for ${info.label}${dateDescription}.`;
    }


    // Create the chart the first time.
    if (!chart) {

        chart = new Chart(canvas, {

            type: "scatter",

            data: {
                datasets: [{
                    label: info.label,
                    data: points,
                    pointRadius: 4,
                    pointHoverRadius: 7
                }]
            },

            options: {

                responsive: true,
                maintainAspectRatio: false,

                scales: {

                    x: {

                        type: "linear",

                        title: {
                            display: true,
                            text: "Time"
                        },

                        ticks: {
                            maxTicksLimit: 8,

                            callback: value => {
                                return new Date(
                                    Number(value)
                                ).toLocaleString();
                            }
                        }
                    },

                    y: {

                        title: {
                            display: true,

                            text:
                                info.label +
                                (info.unit
                                    ? ` (${info.unit})`
                                    : "")
                        }
                    }
                },

                // Zoom and tooltip must be separate plugins.
                plugins: {

                    zoom: {

                        pan: {
                            enabled: true,
                            mode: "x",
                            modifierKey: "alt"
                        },

                        zoom: {

                            wheel: {
                                enabled: true,
                                modifierKey: "ctrl",
                                speed: 0.1
                            },

                            drag: {
                                enabled: true,
                                modifierKey: "shift",
                                threshold: 10
                            },

                            pinch: {
                                enabled: true
                            },

                            mode: "x"
                        }
                    },

                    tooltip: {

                        callbacks: {

                            title: items => {
                                return new Date(
                                    items[0].parsed.x
                                ).toLocaleString();
                            },

                            label: item => {
                                return (
                                    `${info.label}: ${item.parsed.y}` +
                                    (info.unit
                                        ? ` ${info.unit}`
                                        : "")
                                );
                            }
                        }
                    }
                }
            }
        });

        return;
    }


    // Update the existing graph without recreating it.
    chart.data.datasets[0].data = points;
    chart.data.datasets[0].label = info.label;

    chart.options.scales.y.title.text =
        info.label +
        (info.unit ? ` (${info.unit})` : "");

    chart.options.plugins.tooltip.callbacks.label =
        item => {

            return (
                `${info.label}: ${item.parsed.y}` +
                (info.unit ? ` ${info.unit}` : "")
            );
        };

    chart.update("none");
}


// Update the footer timestamp.
// This always represents the newest received reading,
// regardless of the currently selected date filter.
function updateLastUpdated() {

    const lastUpdated =
        document.getElementById("lastUpdated");

    if (!lastUpdated || allReadings.length === 0) {
        return;
    }

    const validReadings = allReadings
        .filter(row =>
            Number.isFinite(parseTimestamp(row.timestamp))
        );

    if (validReadings.length === 0) {
        return;
    }

    const latestReading = validReadings.reduce(
        (latest, current) => {

            return parseTimestamp(current.timestamp) >
                   parseTimestamp(latest.timestamp)
                ? current
                : latest;

        }
    );

    const timestamp =
        parseTimestamp(latestReading.timestamp);

    lastUpdated.textContent =
        "Last received update: " +
        new Date(timestamp).toLocaleString();
}


// Escape CSV values so commas and quotation marks
// don't corrupt the exported file.
function csvCell(value) {

    if (value === null || value === undefined) {
        return "";
    }

    const text = String(value);

    return `"${text.replace(/"/g, '""')}"`;
}


// Download the currently filtered readings.
function downloadCSV() {

    const readings = getFilteredReadings();

    if (readings.length === 0) {

        alert("There are no readings to download.");

        return;
    }

    const headers = [
        "id",
        "timestamp",
        "smoke",
        "temperature",
        "humidity",
        "co",
        "battery",
        "batt_temp",
        "batt_volt",
        "batt_curr",
        "alarm",
        "USB_conn",
        "classification"
    ];

    
const rows = readings.map(row => [

    row.id,
    formatTimestampForCSV(row.timestamp),
    row.smoke,
    row.temperature,
    row.humidity,
    row.co,
    row.battery,
    row.batt_temp,
    row.batt_volt,
    row.batt_curr,
    row.alarm,
    row.USB_conn,
    row.classification

]);


    const csv = [

        headers.map(csvCell).join(","),

        ...rows.map(row =>
            row.map(csvCell).join(",")
        )

    ].join("\n");


    const blob = new Blob([csv], {
        type: "text/csv;charset=utf-8;"
    });

    const url = URL.createObjectURL(blob);

    const link = document.createElement("a");

    link.href = url;
    link.download = "smoke_detector_data.csv";

    document.body.appendChild(link);

    link.click();

    document.body.removeChild(link);

    URL.revokeObjectURL(url);
}


// Event listeners.

// Change sensor selection.
select.addEventListener("change", updateChart);


// Zoom in on the time axis.
function zoomIn() {

    if (chart) {
        chart.zoom({ x: 1.25 }, "none");
    }

}


// Zoom out on the time axis.
function zoomOut() {

    if (chart) {
        chart.zoom({ x: 1 / 1.25 }, "none");
    }

}


// Return to the original graph view.
function resetZoom() {

    if (chart && typeof chart.resetZoom === "function") {
        chart.resetZoom("none");
    }

}


// Zoom button event listeners.
zoomInButton.addEventListener("click", zoomIn);
zoomOutButton.addEventListener("click", zoomOut);
resetZoomButton.addEventListener("click", resetZoom);


// Apply date range.
applyDateButton.addEventListener(
    "click",
    applyDateFilter
);

// Clear date range.
clearDateButton.addEventListener(
    "click",
    clearDateFilter
);

// Download CSV.
downloadButton.addEventListener(
    "click",
    downloadCSV
);


// Initial data retrieval.
loadReadings();


// Refresh historical readings every 10 seconds.
// The currently applied date range remains active.
setInterval(loadReadings, 10000);
