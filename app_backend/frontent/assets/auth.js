
// Shared authentication controls.

const logoutButton = document.getElementById("logoutButton");

if (logoutButton) {

    // On the landing page, show Logout only if signed in.
    if (window.location.pathname === "/") {

        logoutButton.hidden = true;

        fetch("/api/auth/me", {
            method: "GET",
            credentials: "same-origin",
            cache: "no-store"
        })
        .then(response => {
            logoutButton.hidden = !response.ok;
        })
        .catch(error => {
            console.error("Session check failed:", error);
            logoutButton.hidden = true;
        });

    }

    // Log out the current user.
    logoutButton.addEventListener("click", async () => {

        logoutButton.disabled = true;

        try {

            const response = await fetch("/api/auth/logout", {
                method: "POST",
                credentials: "same-origin",
                cache: "no-store"
            });

            if (!response.ok) {
                throw new Error("Logout failed.");
            }

            window.location.replace("/");

        } catch (error) {

            console.error("Logout error:", error);

            alert("Could not log out. Please try again.");

            logoutButton.disabled = false;
        }

    });
}
