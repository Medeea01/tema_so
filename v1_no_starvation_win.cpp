#include <iostream>
#include <fstream>
#include <vector>
#include <deque>
#include <windows.h>

using namespace std;

const int W = 4;
const int DIR_NONE = -1;
const int DIR_N = 0;
const int DIR_S = 1;

struct Car {
    int id;
    int dir;
    int weight;
    int arrival_ms;
    int cross_ms;
    HANDLE sem;
};

HANDLE mutex_sem;
int bridge_dir = DIR_NONE;
int bridge_weight = 0;
int bridge_count = 0;
deque<Car*> wait_q;

LARGE_INTEGER qpc_freq;
LARGE_INTEGER qpc_start;
ofstream log_file;

long long get_time_us() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return ((now.QuadPart - qpc_start.QuadPart) * 1000000LL) / qpc_freq.QuadPart;
}

void write_log(const Car* c, const char* ev) {
    log_file << get_time_us() << " " << c->id << " "
        << (c->dir == DIR_N ? "N" : "S") << " "
        << c->weight << " NORM " << ev << " "
        << bridge_weight << "\n";
    log_file.flush();
}

Car* create_car(int id, int dir, int w, int arrival, int dur) {
    Car* c = new Car();
    c->id = id;
    c->dir = dir;
    c->weight = w;
    c->arrival_ms = arrival;
    c->cross_ms = dur;
    c->sem = CreateSemaphoreA(NULL, 0, 1, NULL);
    return c;
}

// No starvation protection: enters if same direction and weight fits
bool can_enter(const Car* c) {
    if (bridge_count == 0) return c->weight <= W;
    return (bridge_dir == c->dir && bridge_weight + c->weight <= W);
}

void enter_bridge(Car* c) {
    bridge_dir = c->dir;
    bridge_weight += c->weight;
    bridge_count++;
    write_log(c, "ENTER");
}

void wake_next() {
    for (auto it = wait_q.begin(); it != wait_q.end(); ++it) {
        if (can_enter(*it)) {
            Car* next = *it;
            wait_q.erase(it);
            ReleaseSemaphore(next->sem, 1, NULL);
            return;
        }
    }
    ReleaseSemaphore(mutex_sem, 1, NULL);
}

DWORD WINAPI car_thread(LPVOID arg) {
    Car* c = (Car*)arg;
    if (c->arrival_ms > 0) Sleep(c->arrival_ms);

    WaitForSingleObject(mutex_sem, INFINITE);
    write_log(c, "REQ");

    if (can_enter(c)) {
        enter_bridge(c);
        ReleaseSemaphore(mutex_sem, 1, NULL);
    }
    else {
        wait_q.push_back(c);
        ReleaseSemaphore(mutex_sem, 1, NULL);

        WaitForSingleObject(c->sem, INFINITE);
        enter_bridge(c);
        wake_next();
    }

    Sleep(c->cross_ms);

    WaitForSingleObject(mutex_sem, INFINITE);
    bridge_weight -= c->weight;
    bridge_count--;
    if (bridge_count == 0) bridge_dir = DIR_NONE;
    write_log(c, "EXIT");
    wake_next();

    return 0;
}

void run_scenario(int type) {
    vector<Car*> cars;
    string filename;

    if (type == 1) {
        filename = "log_v1_win_opposite.txt";
        cars.push_back(create_car(1, DIR_N, 2, 0, 80));
        cars.push_back(create_car(2, DIR_S, 1, 15, 50));
        for (int i = 0; i < 10; i++) {
            cars.push_back(create_car(3 + i, DIR_N, 1, 25 + i * 35, 80));
        }
    }
    else {
        filename = "log_v1_win_heavy.txt";
        cars.push_back(create_car(1, DIR_N, 2, 0, 120));
        cars.push_back(create_car(2, DIR_N, 3, 15, 50));
        for (int i = 0; i < 8; i++) {
            cars.push_back(create_car(3 + i, DIR_N, 2, 30 + i * 50, 110));
        }
    }

    log_file.open(filename);
    bridge_dir = DIR_NONE;
    bridge_weight = 0;
    bridge_count = 0;
    wait_q.clear();
    mutex_sem = CreateSemaphoreA(NULL, 1, 1, NULL);
    QueryPerformanceFrequency(&qpc_freq);
    QueryPerformanceCounter(&qpc_start);

    vector<HANDLE> threads(cars.size());
    for (size_t i = 0; i < cars.size(); i++) {
        threads[i] = CreateThread(NULL, 0, car_thread, cars[i], 0, NULL);
    }
    for (size_t i = 0; i < cars.size(); i++) {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
        CloseHandle(cars[i]->sem);
        delete cars[i];
    }

    CloseHandle(mutex_sem);
    log_file.close();
}

int main() {
    run_scenario(1);
    run_scenario(2);
    cout << "Done! Generated log_v1_win_opposite.txt and log_v1_win_heavy.txt" << endl;
    return 0;
}