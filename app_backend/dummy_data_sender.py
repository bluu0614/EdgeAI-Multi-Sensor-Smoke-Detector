
import requests
import random
import time
import os
import uuid
import copy

URL = "https://smoke-detector.oryx-diatonic.ts.net/api/readings"


#device key for reference "lywbuAiIBIke4eO6IPWF6nCJ9gc7FCoXcCBgfXIVFQM"
# Retrieve the device API key from Windows.
DEVICE_API_KEY = os.getenv("SMOKE_DEVICE_API_KEY")
#DEVICE_API_KEY = "lywbuAiIBIke4eO6IPWF6nCJ9gc7FCoXcCBgfXIVFQ"

if not DEVICE_API_KEY:
    raise RuntimeError("Device API key is missing!")

HEADERS = {
    "X-Device-Key": DEVICE_API_KEY
}

MAX_RETRIES = 3
SEND_INTERVAL = 10


# Generate normal sensor readings.
def generate_normal_reading():
    return {
        "smoke": round(random.uniform(0.2, 0.6), 2),
        "temperature": round(random.uniform(23, 27), 1),
        "humidity": round(random.uniform(45, 55), 1),
        "co": round(random.uniform(0, 100), 1),
        "battery": round(random.uniform(90, 100), 1),
        "batt_temp": round(random.uniform(0, 30), 1),
        "batt_volt": round(random.uniform(0, 5), 1),
        "batt_curr": round(random.uniform(0, 10), 1),
        "alarm": random.randint(0, 1),
        "USB_conn": random.randint(0, 1),
        "classification": random.choice(
            ["Normal", "Smoke", "Fire", "CO"]
        )
    }


# Generate physically unusual sensor readings.
# These should STILL be accepted if both copies match.
def generate_unusual_reading():
    return {
        "smoke": round(random.uniform(100, 500), 2),
        "temperature": round(random.uniform(150, 300), 1),
        "humidity": round(random.uniform(100, 200), 1),
        "co": round(random.uniform(100000, 2000000), 1),
        "battery": round(random.uniform(-50, 150), 1),
        "batt_temp": round(random.uniform(100, 300), 1),
        "batt_volt": round(random.uniform(-10, 20), 1),
        "batt_curr": round(random.uniform(-10, 50), 1),
        "alarm": 1,
        "USB_conn": random.randint(0, 1),
        "classification": "TEST_UNUSUAL"
    }


# Create the two copies based on the selected test mode.
def create_payload(mode):

    if mode == "n":
        # Normal: one reading, duplicated.
        reading_1 = generate_normal_reading()
        reading_2 = copy.deepcopy(reading_1)

    elif mode == "b":
        # Mismatch: independently generate two readings.
        reading_1 = generate_normal_reading()
        reading_2 = generate_normal_reading()

    elif mode == "u":
        # Unusual: one unusual reading, duplicated.
        reading_1 = generate_unusual_reading()
        reading_2 = copy.deepcopy(reading_1)

    else:
        raise ValueError("Invalid test mode")

    return {
        "reading_id": uuid.uuid4().hex,
        "reading_1": reading_1,
        "reading_2": reading_2
    }


# Send the payload and handle the server response.
def send_reading(payload):

    for attempt in range(1, MAX_RETRIES + 1):

        try:
            response = requests.post(
                URL,
                json=payload,
                headers=HEADERS,
                timeout=10
            )

            print("HTTP Status:", response.status_code)

            # Handle server errors.
            response.raise_for_status()

            result = response.json()
            status = result.get("status")

            print("Server response:", result)

            if status in ("verified", "already_received"):
                print("SUCCESS: Reading accepted and stored.")

            elif status == "mismatch":
                print("REJECTED: The two readings did not match.")

            else:
                print("WARNING: Unexpected server response.")

            return

        except requests.exceptions.HTTPError as e:
            print("HTTP error:", e)
            return

        except requests.exceptions.RequestException as e:
            print(f"Connection error (attempt {attempt}/{MAX_RETRIES}):", e)

            if attempt < MAX_RETRIES:
                print("Retrying the same reading...")
                time.sleep(2)

    print("FAILED: Could not confirm delivery after all retries.")


# Main program.
print("======================================")
print("       TI SMOKE DETECTOR TESTER")
print("======================================")
print("Enter = Normal reading")
print("n     = Normal reading")
print("b     = Mismatched readings")
print("u     = Unusual but matching readings")
print("q     = Quit")
print("======================================")

while True:

    try:
        mode = input("\nSelect test mode: ").strip().lower()

        if mode == "":
            mode = "n"

        if mode == "q":
            print("Exiting tester.")
            break

        if mode not in ("n", "b", "u"):
            print("Invalid option. Try again.")
            continue

        # Generate a new payload.
        payload = create_payload(mode)

        print("\nReading ID:", payload["reading_id"])
        print("Reading 1:", payload["reading_1"])
        print("Reading 2:", payload["reading_2"])

        # Send both copies in one HTTP request.
        send_reading(payload)

        if mode == "b":
            print("Mismatch test completed.")
        elif mode == "u":
            print("Unusual-reading test completed.")

        time.sleep(SEND_INTERVAL)

    except KeyboardInterrupt:
        print("\nTester stopped.")
        break
