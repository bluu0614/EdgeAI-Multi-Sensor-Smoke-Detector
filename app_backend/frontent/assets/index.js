
// Authentication page elements.
const loginForm = document.getElementById("loginForm");
const registerForm = document.getElementById("registerForm");

const showLoginButton = document.getElementById("showLogin");
const showRegisterButton = document.getElementById("showRegister");

const switchToRegisterButton =
    document.getElementById("switchToRegister");

const switchToLoginButton =
    document.getElementById("switchToLogin");

const authMessage = document.getElementById("authMessage");


// Display the selected authentication form.
function showForm(mode) {

    const showingLogin = mode === "login";

    loginForm.hidden = !showingLogin;
    registerForm.hidden = showingLogin;

    showLoginButton.classList.toggle("active", showingLogin);
    showRegisterButton.classList.toggle("active", !showingLogin);

    showLoginButton.setAttribute(
        "aria-pressed",
        String(showingLogin)
    );

    showRegisterButton.setAttribute(
        "aria-pressed",
        String(!showingLogin)
    );

    authMessage.textContent = "";
    authMessage.className = "auth-message";
}


// Display an error or success message.
function showMessage(message, type = "error") {

    authMessage.textContent = message;
    authMessage.className = `auth-message ${type}`;
}


// Handle login and registration submissions.
async function submitAuthentication(event, endpoint) {

    // Prevent the browser's default form submission.
    // This is especially important because our backend expects JSON.
    event.preventDefault();

    const form = event.currentTarget;

    const submitButton = form.querySelector(
        'button[type="submit"]'
    );

    const formData = new FormData(form);

    const payload = {
        email: formData.get("email"),
        password: formData.get("password")
    };

    submitButton.disabled = true;

    showMessage("Please wait...", "info");

    try {

        const response = await fetch(endpoint, {

            method: "POST",

            headers: {
                "Content-Type": "application/json"
            },

            credentials: "same-origin",

            body: JSON.stringify(payload)

        });

        const result = await response.json();

        if (!response.ok) {
            throw new Error(
                result.detail || "Authentication failed."
            );
        }

        showMessage(
            endpoint.endsWith("/register")
                ? "Account created successfully!"
                : "Login successful!",
            "success"
        );

        // The backend has established the session cookie.
        window.location.assign("/dashboard");

    } catch (error) {

        console.error("Authentication error:", error);

        showMessage(
            typeof error.message === "string"
                ? error.message
                : "Could not connect to the server."
        );

        submitButton.disabled = false;
    }
}


// Switch between forms.
showLoginButton.addEventListener("click", () => {
    showForm("login");
});

showRegisterButton.addEventListener("click", () => {
    showForm("register");
});

switchToRegisterButton.addEventListener("click", () => {
    showForm("register");
});

switchToLoginButton.addEventListener("click", () => {
    showForm("login");
});


// Connect the login form.
loginForm.addEventListener("submit", event => {

    submitAuthentication(
        event,
        "/api/auth/login"
    );

});


// Connect the registration form.
registerForm.addEventListener("submit", event => {

    submitAuthentication(
        event,
        "/api/auth/register"
    );

});


// Initial page setup.
showForm("login");
