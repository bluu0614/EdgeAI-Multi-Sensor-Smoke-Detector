from fastapi import (
    FastAPI,
    HTTPException,
    Request,
    Response,
)
from fastapi.staticfiles import StaticFiles
from fastapi.responses import FileResponse, RedirectResponse
from pydantic import BaseModel, EmailStr, Field

import hashlib
import secrets
import sqlite3
import time

from pwdlib import PasswordHash

import os
import hmac
from pathlib import Path
from dotenv import load_dotenv

#to start reveiving, go to dir w/ main.py and run this command "py -m uvicorn main:app --host 0.0.0.0 --port 8000"
#if adding new reading, delete old .db or renmame, it throws error since it tries fitting new data in old format

#create way of communication between apps
app = FastAPI()

# Public landing page.
@app.get("/")
def home():
    return FileResponse("frontend/index.html")


# Protected dashboard.
@app.get("/dashboard")
def dashboard_page(request: Request):
    try:
        get_current_user(request)
    except HTTPException:
        return RedirectResponse(url="/", status_code=303)

    return FileResponse(
    "frontend/dashboard.html",
    headers={"Cache-Control": "no-store"}
)


# Protected graphs page.
@app.get("/graphs")
def graphs_page(request: Request):
    try:
        get_current_user(request)
    except HTTPException:
        return RedirectResponse(url="/", status_code=303)

    return FileResponse(
    "frontend/graphs.html",
    headers={"Cache-Control": "no-store"}
)


# Only expose public frontend assets.
app.mount(
    "/assets",
    StaticFiles(directory="frontend/assets"),
    name="assets",
)
#writes to this
DATABASE = "smoke_detector.db"

# Load device authentication configuration.
ENV_FILE = Path(__file__).resolve().parent / "device_auth.env"
load_dotenv(str(ENV_FILE))

# SHA-256 hash of the authorized device key.
DEVICE_API_KEY_HASH = os.getenv(
    "DEVICE_API_KEY_HASH", ""
).strip().lower()

#gets sensor readings, float = decimal, int = integer, str= string, bool = boolean
class SensorReading(BaseModel):
    smoke: float
    temperature: float
    humidity: float
    co: float
    batt_temp: float
    batt_volt: float
    batt_curr: float
    battery: float
    alarm: bool
    USB_conn: bool
    classification: str
    
# Receives two copies of the same sensor reading.
class VerificationRequest(BaseModel):
    reading_id: str = Field(min_length=1, max_length=64)
    reading_1: SensorReading
    reading_2: SensorReading

# Account information submitted during registration.
class RegisterRequest(BaseModel):
    email: EmailStr
    password: str = Field(min_length=12, max_length=128)


# Credentials submitted during login.
class LoginRequest(BaseModel):
    email: EmailStr
    password: str = Field(min_length=1, max_length=128)


# Recommended secure password hashing implementation.
password_hash = PasswordHash.recommended()

# Used to perform a password verification even when an email
# does not exist, reducing timing differences during login.
DUMMY_PASSWORD_HASH = password_hash.hash(
    "not-a-real-user-password"
)

# Browser session configuration.
SESSION_COOKIE_NAME = "__Host-smoke_session"

# Users must log in again after 12 hours.
SESSION_LIFETIME_SECONDS = 12 * 60 * 60

#for creating .db file if it does not exist as DATABASE name
def init_database():

    #opens .db file, if it DNE, will create one of DATABASE name assigned to it, /w conn being connection to it
    conn = sqlite3.connect(DATABASE)

    #makes table in SQL, the CREATE TABLE... makes it if one does not exist
    #id is number of data packet, increasing after each one
    #timestamp autorecords when server/device received info
    #rest are for sensors
    #REAL is for decimal, INTEGER for int or bool, bool DNE in SQL, TEXT for string, BLOB for binary data i.e images, files
    #this one makes for all readings

    #output last received timestamp, smoke, temp, humidity, CO ppm, battery %, confidence %, and alarm state
    conn.execute("""
        CREATE TABLE IF NOT EXISTS readings (    
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            timestamp DATETIME DEFAULT CURRENT_TIMESTAMP,
            smoke REAL,
            temperature REAL,
            humidity REAL,
            co REAL,
            battery REAL,
            batt_temp REAL,
            batt_volt REAL,
            batt_curr REAL,
            alarm INTEGER,
            USB_conn INTEGER,
            classification TEXT
            
        )
    """)
    
        # Add reading_id to existing databases if it doesn't exist.
    columns = {
        row[1]
        for row in conn.execute(
            "PRAGMA table_info(readings)"
        ).fetchall()
    }

    if "reading_id" not in columns:
        conn.execute(
            "ALTER TABLE readings ADD COLUMN reading_id TEXT"
        )

    # Prevent the same reading from being saved twice.
    conn.execute("""
        CREATE UNIQUE INDEX IF NOT EXISTS idx_readings_id
        ON readings(reading_id)
    """)
    
    #this one makes for just latest reading
    conn.execute("""
        CREATE TABLE IF NOT EXISTS latest (    
            id INTEGER PRIMARY KEY,
            timestamp DATETIME DEFAULT CURRENT_TIMESTAMP,
            smoke REAL,
            temperature REAL,
            humidity REAL,
            co REAL,
            battery REAL,
            batt_temp REAL,
            batt_volt REAL,
            batt_curr REAL,
            alarm INTEGER,
            USB_conn INTEGER,
            classification TEXT
        )
    """)

    # Stores registered user accounts.
    # Passwords are saved as hashes, never as plain text.
    conn.execute("""
        CREATE TABLE IF NOT EXISTS users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            email TEXT NOT NULL COLLATE NOCASE UNIQUE,
            password_hash TEXT NOT NULL,
            role TEXT NOT NULL DEFAULT 'user'
                CHECK (role IN ('user', 'admin')),
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            is_active INTEGER NOT NULL DEFAULT 1
        )
    """)

    # Stores active login sessions.
    # The session token itself will not be stored in this table.
    conn.execute("""
        CREATE TABLE IF NOT EXISTS sessions (
            token_hash TEXT PRIMARY KEY,
            user_id INTEGER NOT NULL,
            created_at INTEGER NOT NULL,
            expires_at INTEGER NOT NULL,
            FOREIGN KEY (user_id)
                REFERENCES users(id)
                ON DELETE CASCADE
        )
    """)

    # Makes it faster to find sessions belonging to a user.
    conn.execute("""
        CREATE INDEX IF NOT EXISTS idx_sessions_user_id
        ON sessions(user_id)
    """)
    #saves and closes
    # saves /w commit and closes w/ close
    conn.commit()
    conn.close()

# Creates a new authenticated session.
def create_session(user_id: int, response: Response):
    # Generate an unpredictable session token.
    token = secrets.token_urlsafe(32)

    # Store only a hash of the token in SQLite.
    token_hash = hashlib.sha256(
        token.encode("utf-8")
    ).hexdigest()

    now = int(time.time())
    expires_at = now + SESSION_LIFETIME_SECONDS

    with sqlite3.connect(DATABASE) as conn:
        # Remove expired sessions.
        conn.execute(
            "DELETE FROM sessions WHERE expires_at <= ?",
            (now,)
        )

        conn.execute("""
            INSERT INTO sessions
                (token_hash, user_id, created_at, expires_at)
            VALUES (?, ?, ?, ?)
        """, (
            token_hash,
            user_id,
            now,
            expires_at,
        ))

    # Send the original token to the browser in a protected cookie.
    response.set_cookie(
        key=SESSION_COOKIE_NAME,
        value=token,
        max_age=SESSION_LIFETIME_SECONDS,
        httponly=True,
        secure=True,
        samesite="lax",
        path="/",
    )


# Checks whether a browser has a valid session.
def get_current_user(request: Request):
    token = request.cookies.get(SESSION_COOKIE_NAME)

    if not token:
        raise HTTPException(
            status_code=401,
            detail="Authentication required."
        )

    token_hash = hashlib.sha256(
        token.encode("utf-8")
    ).hexdigest()

    now = int(time.time())

    with sqlite3.connect(DATABASE) as conn:
        conn.row_factory = sqlite3.Row

        user = conn.execute("""
            SELECT
                users.id,
                users.email,
                users.role
            FROM sessions
            JOIN users
                ON sessions.user_id = users.id
            WHERE sessions.token_hash = ?
              AND sessions.expires_at > ?
              AND users.is_active = 1
        """, (
            token_hash,
            now,
        )).fetchone()

        # Remove the presented token if it is no longer valid.
        if user is None:
            conn.execute(
                "DELETE FROM sessions WHERE token_hash = ?",
                (token_hash,)
            )

    if user is None:
        raise HTTPException(
            status_code=401,
            detail="Invalid or expired session."
        )

    return dict(user)

# Verify that a sensor submission comes from an authorized device.
def verify_device_key(request: Request):

    # Fail closed if the server has no valid device configuration.
    if (
        len(DEVICE_API_KEY_HASH) != 64
        or any(c not in "0123456789abcdef"
               for c in DEVICE_API_KEY_HASH)
    ):
        raise HTTPException(
            status_code=503,
            detail="Device authentication is not configured."
        )

    # Retrieve the device key from the HTTP request.
    provided_key = request.headers.get("X-Device-Key")

    if not provided_key:
        raise HTTPException(
            status_code=401,
            detail="Invalid device credentials."
        )

    # Hash the submitted key.
    provided_hash = hashlib.sha256(
        provided_key.encode("utf-8")
    ).hexdigest()

    # Compare hashes without leaking timing information.
    if not hmac.compare_digest(
        provided_hash,
        DEVICE_API_KEY_HASH
    ):
        raise HTTPException(
            status_code=401,
            detail="Invalid device credentials."
        )

# Register a new account.
@app.post("/api/auth/register", status_code=201)
def register(payload: RegisterRequest, response: Response):
    email = str(payload.email).strip().lower()

    # Hash the password before it is stored.
    hashed_password = password_hash.hash(payload.password)

    try:
        with sqlite3.connect(DATABASE) as conn:
            cursor = conn.execute("""
                INSERT INTO users (email, password_hash)
                VALUES (?, ?)
            """, (
                email,
                hashed_password,
            ))

            user_id = cursor.lastrowid

    except sqlite3.IntegrityError:
        raise HTTPException(
            status_code=409,
            detail="An account with this email already exists."
        )

    # Automatically log in the new user.
    create_session(user_id, response)

    return {
        "status": "registered",
        "user": {
            "id": user_id,
            "email": email,
            "role": "user",
        }
    }


# Log in to an existing account.
@app.post("/api/auth/login")
def login(payload: LoginRequest, response: Response):
    email = str(payload.email).strip().lower()

    with sqlite3.connect(DATABASE) as conn:
        conn.row_factory = sqlite3.Row

        user = conn.execute("""
            SELECT id, email, password_hash, role, is_active
            FROM users
            WHERE email = ?
        """, (email,)).fetchone()

    if user is None:
        # Perform a dummy verification when the account is missing.
        password_hash.verify(
            payload.password,
            DUMMY_PASSWORD_HASH
        )
        valid_password = False
    else:
        valid_password = password_hash.verify(
            payload.password,
            user["password_hash"]
        )

    if (
        user is None
        or not valid_password
        or not user["is_active"]
    ):
        raise HTTPException(
            status_code=401,
            detail="Invalid email or password."
        )

    # Create a fresh session after a successful login.
    create_session(user["id"], response)

    return {
        "status": "logged_in",
        "user": {
            "id": user["id"],
            "email": user["email"],
            "role": user["role"],
        }
    }


# Check the identity associated with the current session.
@app.get("/api/auth/me")
def auth_me(request: Request):
    user = get_current_user(request)

    return {
        "id": user["id"],
        "email": user["email"],
        "role": user["role"],
    }


# Log out and invalidate the current session.
@app.post("/api/auth/logout")
def logout(request: Request, response: Response):
    token = request.cookies.get(SESSION_COOKIE_NAME)

    if token:
        token_hash = hashlib.sha256(
            token.encode("utf-8")
        ).hexdigest()

        with sqlite3.connect(DATABASE) as conn:
            conn.execute(
                "DELETE FROM sessions WHERE token_hash = ?",
                (token_hash,)
            )

    # Remove the browser's cookie.
    response.delete_cookie(
        key=SESSION_COOKIE_NAME,
        path="/",
        secure=True,
        httponly=True,
        samesite="lax",
    )

    return {"status": "logged_out"}


# Receives and verifies two copies of a sensor reading.
@app.post("/api/readings")
def receive_reading(
    payload: VerificationRequest,
    request: Request
):

    # Verify that the request comes from an authorized device.
    verify_device_key(request)

    # Compare the two received readings.
    if payload.reading_1 != payload.reading_2:
        return {
            "status": "mismatch",
            "reading_id": payload.reading_id
        }

    # Both copies match. Use one copy for database storage.
    reading = payload.reading_1

    with sqlite3.connect(DATABASE) as conn:

        # Check whether this reading was already received.
        existing = conn.execute("""
            SELECT id
            FROM readings
            WHERE reading_id = ?
        """, (payload.reading_id,)).fetchone()

        if existing is not None:
            return {
                "status": "already_received",
                "reading_id": payload.reading_id
            }

        # Save the verified reading.
        conn.execute("""
            INSERT INTO readings (
                reading_id,
                smoke,
                temperature,
                humidity,
                co,
                battery,
                batt_temp,
                batt_volt,
                batt_curr,
                alarm,
                USB_conn,
                classification
            )
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        """, (
            payload.reading_id,
            reading.smoke,
            reading.temperature,
            reading.humidity,
            reading.co,
            reading.battery,
            reading.batt_temp,
            reading.batt_volt,
            reading.batt_curr,
            reading.alarm,
            reading.USB_conn,
            reading.classification
        ))

        # Replace the previous latest reading.
        conn.execute("DELETE FROM latest")

        conn.execute("""
            INSERT INTO latest (
                id,
                smoke,
                temperature,
                humidity,
                co,
                battery,
                batt_temp,
                batt_volt,
                batt_curr,
                alarm,
                USB_conn,
                classification
            )
            VALUES (1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        """, (
            reading.smoke,
            reading.temperature,
            reading.humidity,
            reading.co,
            reading.battery,
            reading.batt_temp,
            reading.batt_volt,
            reading.batt_curr,
            reading.alarm,
            reading.USB_conn,
            reading.classification
        ))

    # Confirm successful verification and storage.
    return {
        "status": "verified",
        "reading_id": payload.reading_id
    }

#for sending data to other devices/apps
@app.get("/api/readings")
def get_readings(request: Request):

    #require auth user
    get_current_user(request)

    #connects/opend .db file
    conn = sqlite3.connect(DATABASE)

    #gives access to rows/datapackets by name rather thatn list of values
    conn.row_factory = sqlite3.Row

    #fetching reading of each row by order of descending timestamp
    rows = conn.execute("""
        SELECT *
        FROM readings
        ORDER BY timestamp DESC
    """).fetchall()

    #closes .db
    conn.close()

    #returns data for each row cleanly
    return [dict(row) for row in rows]

#is only the latest reading
@app.get("/api/latest")
def get_latest(request: Request):

    #require auth user
    get_current_user(request)

    #connect and split into readable sections
    conn = sqlite3.connect(DATABASE)
    conn.row_factory = sqlite3.Row

    #fetching only one/latest reading
    row = conn.execute("""
        SELECT *
        FROM latest
        WHERE id = 1
    """).fetchone()

    conn.close()

    if row is None:
        return {"message": "No readings available"}

    return dict(row)

#runs func of inserting new data
init_database()
