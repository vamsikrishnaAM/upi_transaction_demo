#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEN 80
#define MAX_TXN 1000
#define MASTER_PWD "7112"

typedef struct {
    char username[MAX_LEN];
    unsigned long passwordHash;
    float balance;
} User;

char *bankFiles[] = {"sbi.txt", "axis.txt", "hdfc.txt", "icic.txt"};
char *thirdPartyApps[] = {"PhonePe", "GPay"};

/* ---------- Lightweight hash function (DJB2) ---------- */
unsigned long hashPassword(const char *str) {
    unsigned long hash = 5381;
    int c;
    while ((c = *str++))
        hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
    return hash;
}

/* ---------- Utility: parse username@bank ---------- */
void extractUserBank(const char *input, char *username, char *bank) {
    const char *pos = strchr(input, '@');
    if (pos != NULL) {
        int ulen = pos - input;
        strncpy(username, input, ulen);
        username[ulen] = '\0';
        strcpy(bank, pos + 1);
    } else {
        username[0] = '\0';
        bank[0] = '\0';
    }
}

/* ---------- Load user (with auto password migration) ---------- */
int loadUser(const char *filename, const char *username, User *u) {
    FILE *fp = fopen(filename, "r");
    if (!fp) return 0;
    int found = 0;
    User temp[200];
    int count = 0;

    while (fscanf(fp, "%79s %lu %f", temp[count].username, &temp[count].passwordHash, &temp[count].balance) != EOF) {
        if (strcmp(temp[count].username, username) == 0) found = 1;
        count++;
    }
    fclose(fp);

    if (!found) return 0;

    /* Check if passwordHash seems too small (old plain-text?) */
    for (int i = 0; i < count; i++) {
        if (strcmp(temp[i].username, username) == 0) {
            if (temp[i].passwordHash < 100000000) { // likely plain text
                char pwd[80];
                sprintf(pwd, "%lu", temp[i].passwordHash); // read as number
                temp[i].passwordHash = hashPassword(pwd);
            }
            *u = temp[i];
        }
    }

    /* Rewrite the file to migrate passwords if needed */
    fp = fopen(filename, "w");
    for (int i = 0; i < count; i++)
        fprintf(fp, "%s %lu %.2f\n", temp[i].username, temp[i].passwordHash, temp[i].balance);
    fclose(fp);

    return 1;
}

/* ---------- Save/Update user ---------- */
void saveUser(const char *filename, User u) {
    FILE *fp = fopen(filename, "r");
    User temp[200];
    int count = 0, found = 0;

    if (fp) {
        while (fscanf(fp, "%79s %lu %f", temp[count].username, &temp[count].passwordHash, &temp[count].balance) != EOF) {
            if (strcmp(temp[count].username, u.username) == 0) {
                temp[count] = u;
                found = 1;
            }
            count++;
        }
        fclose(fp);
    }

    if (!found) temp[count++] = u;

    fp = fopen(filename, "w");
    for (int i = 0; i < count; i++)
        fprintf(fp, "%s %lu %.2f\n", temp[i].username, temp[i].passwordHash, temp[i].balance);
    fclose(fp);
}

/* ---------- Signup ---------- */
void signup() {
    char uid[MAX_LEN], bank[MAX_LEN], pwd[MAX_LEN];
    float balance;
    User u;

    printf("Enter username@bank (example: vamsi@sbi): ");
    scanf("%79s", uid);
    extractUserBank(uid, u.username, bank);

    if (u.username[0] == '\0' || bank[0] == '\0') {
        printf("❌ Invalid format. Use username@bank\n");
        return;
    }

    printf("Enter password: ");
    scanf("%79s", pwd);
    printf("Enter initial balance: ");
    scanf("%f", &balance);

    u.passwordHash = hashPassword(pwd);
    u.balance = balance;

    char filename[64];
    sprintf(filename, "%s.txt", bank);
    saveUser(filename, u);

    printf("✅ Registration successful in %s\n", filename);
}

/* ---------- Notifications ---------- */
void sendNotification(const char *userfull, const char *message) {
    char filename[100];
    sprintf(filename, "%s_notify.txt", userfull);
    FILE *fp = fopen(filename, "a");
    if (!fp) return;
    fprintf(fp, "%s\n", message);
    fclose(fp);
}

void pushNotifications(const char *senderFull, const char *receiverFull, float amount) {
    char msgSender[MAX_LEN*2], msgReceiver[MAX_LEN*2];

    sprintf(msgSender, "💸 Rs %.2f debited from your account. Sent to %s", amount, receiverFull);
    sprintf(msgReceiver, "💰 Rs %.2f credited to your account. Received from %s", amount, senderFull);

    printf("\n[Notification to %s]\n%s\n", senderFull, msgSender);
    printf("\n[Notification to %s]\n%s\n", receiverFull, msgReceiver);

    sendNotification(senderFull, msgSender);
    sendNotification(receiverFull, msgReceiver);
}

/* ---------- NPCI transfer ---------- */
int npci_core(const char *sUID, const char *rUID, float amount, const char *senderPwd) {
    char sUser[MAX_LEN], sBank[MAX_LEN], rUser[MAX_LEN], rBank[MAX_LEN];
    User sender, receiver;

    extractUserBank(sUID, sUser, sBank);
    extractUserBank(rUID, rUser, rBank);
    if (sUser[0]==0 || rUser[0]==0 || sBank[0]==0 || rBank[0]==0) {
        printf("❌ Invalid user format. Use username@bank\n");
        return 0;
    }

    char sFile[64], rFile[64];
    sprintf(sFile, "%s.txt", sBank);
    sprintf(rFile, "%s.txt", rBank);

    if (!loadUser(sFile, sUser, &sender)) { printf("❌ Sender not found!\n"); return 0; }
    if (!loadUser(rFile, rUser, &receiver)) { printf("❌ Receiver not found!\n"); return 0; }

    if (sender.passwordHash != hashPassword(senderPwd)) { printf("❌ Incorrect sender password!\n"); return 0; }
    if (amount <= 0) { printf("❌ Invalid amount!\n"); return 0; }
    if (sender.balance < amount) { printf("❌ Insufficient balance!\n"); return 0; }

    sender.balance -= amount;
    receiver.balance += amount;

    saveUser(sFile, sender);
    saveUser(rFile, receiver);

    char fullSender[MAX_LEN], fullReceiver[MAX_LEN];
    sprintf(fullSender, "%s@%s", sUser, sBank);
    sprintf(fullReceiver, "%s@%s", rUser, rBank);

    /* Log transaction */
    FILE *fp = fopen("transactions.txt", "a");
    if (fp) {
        fprintf(fp, "%s -> %s | Amount: %.2f | Sender Balance: %.2f\n", fullSender, fullReceiver, amount, sender.balance);
        fclose(fp);
    }

    /* Send notifications */
    pushNotifications(fullSender, fullReceiver, amount);

    printf("✅ Transaction successful: %s sent %.2f to %s\n", fullSender, amount, fullReceiver);
    return 1;
}

/* ---------- View notifications ---------- */
void viewUserNotifications(const char *uid) {
    char filename[100];
    sprintf(filename, "%s_notify.txt", uid);
    FILE *fp = fopen(filename, "r");
    if (!fp) { printf("⚠️ No notifications yet.\n"); return; }

    printf("\n--- Notifications for %s ---\n", uid);
    char line[200];
    int count = 0;
    while (fgets(line, sizeof(line), fp)) {
        printf("%s", line);
        count++;
    }
    if (count == 0) printf("No notifications.\n");
    fclose(fp);
    printf("-----------------------------\n");
}

/* ---------- Clear notifications ---------- */
void clearUserNotifications(const char *uid) {
    char filename[100];
    sprintf(filename, "%s_notify.txt", uid);
    FILE *fp = fopen(filename, "w");
    if (fp) fclose(fp);
    printf("🗑️ Notifications cleared for %s\n", uid);
}

/* ---------- Mini statement ---------- */
void miniStatementAuth(const char *uid, int lastN) {
    FILE *fp = fopen("transactions.txt", "r");
    if (!fp) { printf("⚠️ No transactions yet.\n"); return; }

    char *matches[MAX_TXN];
    int mcount = 0;
    char buf[256];
    while (fgets(buf, sizeof(buf), fp)) {
        if (strstr(buf, uid)) {
            matches[mcount] = strdup(buf);
            mcount++;
            if (mcount >= MAX_TXN) break;
        }
    }
    fclose(fp);

    printf("\n--- Mini Statement (last %d) for %s ---\n", lastN, uid);
    if (mcount == 0) printf("No transactions found.\n");
    else {
        int start = (mcount > lastN) ? (mcount - lastN) : 0;
        for (int i = start; i < mcount; ++i) printf("%s", matches[i]);
    }
    printf("--------------------------------------\n");

    for (int i = 0; i < mcount; ++i) free(matches[i]);
}

/* ---------- Third-party app session ---------- */
void thirdPartyAppSession(const char *appName) {
    char uid[MAX_LEN], pwd[MAX_LEN];

    printf("\n--- %s Login ---\n", appName);
    printf("Enter username@bank: ");
    scanf("%79s", uid);
    printf("Enter password: ");
    scanf("%79s", pwd);

    char username[MAX_LEN], bank[MAX_LEN];
    User u;
    extractUserBank(uid, username, bank);
    if (!loadUser(strcat(strcpy(uid, bank), ".txt"), username, &u)) { printf("❌ User not found!\n"); return; }
    if (u.passwordHash != hashPassword(pwd)) { printf("❌ Incorrect password!\n"); return; }

    printf("✅ Logged into %s as %s@%s\n", appName, username, bank);

    int choice;
    do {
        printf("\n[%s] Options for %s@%s\n", appName, username, bank);
        printf("1. 💳 Check Balance\n2. 💸 Transfer Money\n3. 📑 View Transactions\n4. 📜 Mini Statement (last 5)\n5. 🔔 View Notifications\n6. 🗑️ Clear Notifications\n7. 🔑 Change Password\n8. 🚪 Logout\nEnter choice: ");
        scanf("%d", &choice);

        if (choice == 1) {
            printf("💰 Balance: %.2f\n", u.balance);
        } else if (choice == 2) {
            char receiver[MAX_LEN], spwd[MAX_LEN];
            float amt;
            printf("Enter receiver username@bank: ");
            scanf("%79s", receiver);
            printf("Enter amount: ");
            scanf("%f", &amt);
            printf("Enter your password to confirm: ");
            scanf("%79s", spwd);
            char senderFull[MAX_LEN]; sprintf(senderFull, "%s@%s", username, bank);
            if (npci_core(senderFull, receiver, amt, spwd))
                loadUser(strcat(strcpy(uid, bank), ".txt"), username, &u);
        } else if (choice == 3) {
            miniStatementAuth(uid, MAX_TXN);
        } else if (choice == 4) {
            miniStatementAuth(uid, 5);
        } else if (choice == 5) {
            viewUserNotifications(uid);
        } else if (choice == 6) {
            clearUserNotifications(uid);
        } else if (choice == 7) {
            char oldp[MAX_LEN], newp[MAX_LEN];
            printf("Enter current password: ");
            scanf("%79s", oldp);
            if (u.passwordHash != hashPassword(oldp)) printf("❌ Incorrect password!\n");
            else {
                printf("Enter new password: ");
                scanf("%79s", newp);
                u.passwordHash = hashPassword(newp);
                saveUser(strcat(strcpy(uid, bank), ".txt"), u);
                printf("✅ Password changed successfully.\n");
            }
        }
    } while (choice != 8);

    printf("🔒 Logged out of %s\n", appName);
}

/* ---------- Admin view ---------- */
void viewAllTransactions() {
    char mpwd[32];
    printf("Enter master password: ");
    scanf("%31s", mpwd);
    if (strcmp(mpwd, MASTER_PWD) != 0) { printf("❌ Incorrect master password!\n"); return; }

    FILE *fp = fopen("transactions.txt", "r");
    if (!fp) { printf("⚠️ No transactions yet.\n"); return; }
    char line[256];
    printf("\n--- All Transactions ---\n");
    while (fgets(line, sizeof(line), fp)) printf("%s", line);
    fclose(fp);
    printf("-------------------------\n");
}

void viewAllNotificationsMaster() {
    char mpwd[32];
    printf("Enter master password: ");
    scanf("%31s", mpwd);
    if (strcmp(mpwd, MASTER_PWD) != 0) { printf("❌ Incorrect master password!\n"); return; }

    printf("\n--- All Notifications ---\n");
    for (int i = 0; i < 4; i++) {
        FILE *fp = fopen(bankFiles[i], "r");
        if (!fp) continue;
        char username[MAX_LEN]; unsigned long pwdHash; float bal;
        while (fscanf(fp, "%79s %lu %f", username, &pwdHash, &bal) != EOF) {
            char notifyFile[100];
            sprintf(notifyFile, "%s@%s_notify.txt", username, strtok(bankFiles[i], "."));
            FILE *nf = fopen(notifyFile, "r");
            if (nf) {
                char line[200];
                while (fgets(line, sizeof(line), nf)) printf("%s@%s: %s", username, strtok(bankFiles[i], "."), line);
                fclose(nf);
            }
        }
        fclose(fp);
    }
    printf("-------------------------\n");
}

/* ---------- Main Menu ---------- */
int main() {
    int choice;
    do {
        printf("\n=== Mini UPI System ===\n");
        printf("1. Sign Up (username@bank)\n");
        printf("2. Use Third-Party App (PhonePe/GPay)\n");
        printf("3. Direct NPCI Transfer\n");
        printf("4. View All Transactions (Master)\n");
        printf("5. View All Notifications (Master)\n");
        printf("6. Exit\nEnter choice: ");
        scanf("%d", &choice);

        if (choice == 1) signup();
        else if (choice == 2) {
            int apt;
            printf("Select App: 1. PhonePe  2. GPay\nEnter: ");
            scanf("%d", &apt);
            if (apt == 1) thirdPartyAppSession(thirdPartyApps[0]);
            else if (apt == 2) thirdPartyAppSession(thirdPartyApps[1]);
            else printf("❌ Invalid app selection.\n");
        } else if (choice == 3) {
            char sUID[MAX_LEN], rUID[MAX_LEN], spwd[MAX_LEN];
            float amt;
            printf("Enter sender username@bank: ");
            scanf("%79s", sUID);
            printf("Enter sender password: ");
            scanf("%79s", spwd);
            printf("Enter receiver username@bank: ");
            scanf("%79s", rUID);
            printf("Enter amount: ");
            scanf("%f", &amt);
            npci_core(sUID, rUID, amt, spwd);
        } else if (choice == 4) viewAllTransactions();
        else if (choice == 5) viewAllNotificationsMaster();
        else if (choice == 6) printf("👋 Exiting Mini UPI...\n");
        else printf("❌ Invalid option.\n");
    } while (choice != 6);

    return 0;
}
