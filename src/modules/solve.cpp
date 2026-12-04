#define NOMINMAX

#include <bits/stdc++.h>

#ifdef _WIN32
#include <windows.h>
#endif

#pragma GCC optimize("unroll-loops")

#include "libs/CLI11.hpp"
#include "libs/json.hpp"

using namespace std;

using json = nlohmann::json;

int JOB_WEEK_LENGTH     = 5;
int MAX_LESSON_IN_DAY   = 8;
int NUMBER_OF_SHIFTS    = 1;
int SHIFT_CROSSING      = 0;
int TEACHER_MAX_LESSONS = 9;

int SLOTS = 0;

const int MAX_GROUP_SUBJECTS = 10;
const int TEACHER_SMALL_DAY = 5;

int SUBJECT_MULTI_DAY_THRESHOLD = 4;

vector<string> CLASSES_LETTERS = {"-", "А", "Б", "В", "Г", "Д", "Е", "Ж", "З", "И", "К", "Л", "М", "Н", "О", "П", "Р", "С", "Т", "У", "Ф", "Х", "Ц", "Ч", "Ш", "Щ", "Э", "Ю", "Я"};

int iterations = 5e7;
int iteration = 0;

string input = "settings.json";
string output = "null";

static unsigned long long SEED = 0;

static inline uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);

    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;

    return z ^ (z >> 31);
}

struct Xoshiro {
    uint64_t s[4];

    Xoshiro() {
        uint64_t seed = SEED ? (uint64_t) SEED : (((uint64_t) std::random_device{}() << 32) ^ (uint64_t) std::chrono::high_resolution_clock::now().time_since_epoch().count());

        for (auto& value : s) {
            value = splitmix64(seed);
        }
    }

    static inline uint64_t rotl(uint64_t x, int k) {
        return (x << k) | (x >> (64 - k));
    }

    inline uint64_t next() {
        uint64_t result = rotl(s[1] * 5, 7) * 9;
        uint64_t t = s[1] << 17;

        s[2] ^= s[0];
        s[3] ^= s[1];
        s[1] ^= s[2];
        s[0] ^= s[3];

        s[2] ^= t;

        s[3] = rotl(s[3], 45);

        return result;
    }
};

static inline Xoshiro& rng() {
    static Xoshiro instance;

    return instance;
}

inline int randint(int min, int max) {
    return min + (int) (((uint64_t) (uint32_t) (rng().next() >> 32) * (uint64_t) (max - min + 1)) >> 32);
}

inline float rand01() {
    return (rng().next() >> 40) * (1.0f / 16777216.0f);
}

map<int, string> teacherNameByID;
map<string, int> IDByTeacherName;

map<int, string> subjectNameByID;
map<string, int> IDBySubjectName;

map<int, string> classNameByID;
map<string, int> IDByClassName;

map<int, string> classroomGroupNameByID;
map<string, int> IDByClassroomGroupName;

map<int, string> classroomNameByID;
map<string, int> IDByClassroomName;

struct Constant {
    int cls, slot, subjectID;
};

class Data {
public:
    json lessons;

    vector<vector<int>> subjectHoursByClass;

    vector<vector<int>> free;
    vector<vector<int>> reserve;

    map<string, int> hards;
    vector<string> teachers, classes;

    vector<int> classShifts;

    vector<float> hardsById;
    vector<float> capacityDaysByHard{1, 1.4, 1.4, 1, 1.4, 1, 1};

    vector<int> classShiftOffset;
    vector<vector<int>> classesByShift;

    vector<vector<vector<int>>> groups;
    vector<vector<int>> groupMaskBySubject;

    vector<Constant> constants;
    vector<Constant> blocked;

    bool classroomsEnable = false;

    vector<vector<int>> classroomsGroups;
    vector<vector<int>> classroomsTeacher;

    vector<vector<vector<int>>> roomGroupsByTeacherSubject;

    vector<vector<char>> crossing;

    bool anyCrossingForbidden = false;

    Data() {
        ifstream file(input);

        json settings;

        if (file.is_open()) {
            settings = json::parse(file);

        } else {
            throw runtime_error("Can not open input file: " + input);
        }

        JOB_WEEK_LENGTH     = settings["working_days_per_week"];
        MAX_LESSON_IN_DAY   = settings["max_lesson_count_per_day"];
        NUMBER_OF_SHIFTS    = settings["number_of_shifts"];
        SHIFT_CROSSING      = settings["shift_crossing"];
        TEACHER_MAX_LESSONS = settings["max_lesson_for_teacher"];

        SLOTS = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY * NUMBER_OF_SHIFTS;

        for (auto entry : settings["subjects"]) {
            hards[entry[0]] = entry[1];
        }

        for (int number = 1; number <= settings["classes"]["count"].size(); number++) {
            for (int letter = 1; letter <= settings["classes"]["count"][number - 1]; letter++) {
                classes.push_back(to_string(number) + " " + CLASSES_LETTERS[letter]);

                int shift = 0;

                if (settings["classes"].contains("shift") && number - 1 < settings["classes"]["shift"].size()) {
                    auto& entry = settings["classes"]["shift"][number - 1];

                    if (entry.is_array()) {
                        if (letter - 1 < entry.size() && entry[letter - 1].is_number()) {
                            shift = entry[letter - 1];
                        }

                    } else if (entry.is_number()) {
                        shift = entry;
                    }
                }

                classShifts.push_back(max(0, min(shift, NUMBER_OF_SHIFTS - 1)));
            }
        }

        classroomsEnable = settings["classrooms"]["enable"] != 0;

        int groupID = 1;

        set<string> rooms;

        classroomsGroups.push_back(vector<int>());

        for (auto& [name, var] : settings["classrooms"]["rooms"].items()) {
            classroomGroupNameByID[groupID] = name;
            IDByClassroomGroupName[name] = groupID;

            groupID += 1;

            classroomsGroups.push_back(vector<int>());

            for (auto room : var) {
                int index = 0;

                if (rooms.count(room) == 0) {
                    rooms.insert(room);

                    classroomNameByID[rooms.size()] = room;
                    IDByClassroomName[room] = rooms.size();

                    index = rooms.size();

                } else {
                    index = IDByClassroomName[room];
                }

                classroomsGroups.back().push_back(index);
            }
        }

        for (auto& [name, teacher] : settings["teachers"].items()) {
            teachers.push_back(name);

            vector<int> exclude;

            for (int shift = 0; shift < NUMBER_OF_SHIFTS; shift++) {
                for (vector<int> freeSlot : teacher["free"][shift]) {
                    exclude.push_back(JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY * shift + MAX_LESSON_IN_DAY * freeSlot[0] + freeSlot[1]);
                }
            }

            vector<int> reserving;

            if (teacher.contains("reserve") && teacher["reserve"].is_array()) {
                for (int shift = 0; shift < NUMBER_OF_SHIFTS && shift < teacher["reserve"].size(); shift++) {
                    for (vector<int> reserveSlot : teacher["reserve"][shift]) {
                        int value = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY * shift + MAX_LESSON_IN_DAY * reserveSlot[0] + reserveSlot[1];

                        if (value < 0 || value >= SLOTS) {
                            continue;
                        }

                        exclude.push_back(value);
                        reserving.push_back(value);
                    }
                }
            }

            reserve.push_back(reserving);

            free.push_back(vector<int>());

            for (int slot = 0; slot < SLOTS; slot++) {
                bool found = false;

                for (int index = 0; index < exclude.size(); index++) {
                    if (slot == exclude[index]) {
                        found = true;
                        break;
                    }
                }

                if (found) {
                    continue;
                }

                free.back().push_back(slot);
            }
        }

        for (string& cls : classes) {
            lessons[cls] = json::array();

            for (auto& [subject, hours] : settings["classes"]["lessons"][cls].items()) {
                if (hours == 0) {
                    continue;
                }

                vector<string> teacherCandidates;

                for (string& teacher : teachers) {
                    for (auto& subjectEntry : settings["teachers"][teacher]["subjects"]) {
                        if (subjectEntry["subject"] == subject) {
                            bool found = false;

                            for (auto used : subjectEntry["classes"]) {
                                if (used == cls) {
                                    found = true;
                                }
                            }

                            if (found) {
                                teacherCandidates.push_back(teacher);
                            }
                        }
                    }
                }

                if (teacherCandidates.size()) {
                    lessons[cls].push_back({{"subject", subject}, {"teachers", teacherCandidates}, {"hours", hours}});

                } else {
                    cout << "[WARNING] " << cls << " not found teacher for " << subject << "\n";
                }
            }
        }

        for (int index = 0; index < settings["subjects"].size(); index++) {
            subjectNameByID[index + 1] = settings["subjects"][index][0];
            IDBySubjectName[settings["subjects"][index][0]] = index + 1;
        }

        {
            int subjectCount = settings["subjects"].size();

            vector<vector<int>> explicitValue(subjectCount + 1, vector<int>(subjectCount + 1, -1));

            if (settings.contains("crossing") && settings["crossing"].is_object()) {
                for (auto& [si, row] : settings["crossing"].items()) {
                    if (!IDBySubjectName.count(si) || !row.is_object()) {
                        continue;
                    }

                    for (auto& [sj, value] : row.items()) {
                        if (!IDBySubjectName.count(sj)) {
                            continue;
                        }

                        int parsed;

                        if (value.is_boolean()) {
                            parsed = value.get<bool>() ? 1 : 0;

                        } else if (value.is_number()) {
                            parsed = value.get<double>() != 0 ? 1 : 0;

                        } else {
                            continue;
                        }

                        explicitValue[IDBySubjectName[si]][IDBySubjectName[sj]] = parsed;
                    }
                }
            }

            crossing.assign(subjectCount + 1, vector<char>(subjectCount + 1, 1));

            for (int a = 1; a <= subjectCount; a++) {
                for (int b = 1; b <= subjectCount; b++) {
                    if (a == b) {
                        crossing[a][a] = (explicitValue[a][a] == 1) ? 1 : 0;

                    } else {
                        crossing[a][b] = (explicitValue[a][b] == 0 || explicitValue[b][a] == 0) ? 0 : 1;
                    }
                }
            }

            for (int a = 1; a <= subjectCount; a++) {
                for (int b = a + 1; b <= subjectCount; b++) {
                    if (!crossing[a][b]) {
                        anyCrossingForbidden = true;
                    }
                }
            }
        }

        for (int index = 0; index < teachers.size(); index++) {
            teacherNameByID[index + 1] = teachers[index];
            IDByTeacherName[teachers[index]] = index + 1;
        }

        roomGroupsByTeacherSubject.assign(teachers.size() + 1, vector<vector<int>>(settings["subjects"].size() + 1));

        for (auto& [name, teacher] : settings["teachers"].items()) {
            int teacherID = IDByTeacherName[name];

            for (auto& element : teacher["subjects"]) {
                string subject = element["subject"];

                if (!IDBySubjectName.count(subject)) {
                    continue;
                }

                int subjectID = IDBySubjectName[subject];

                vector<int> ids;

                if (element.contains("classrooms")) {
                    for (string group : element["classrooms"]) {
                        if (IDByClassroomGroupName.count(group)) {
                            ids.push_back(IDByClassroomGroupName[group]);

                        } else {
                            cout << "[WARNING] teacher " << name << ": unknown classroom group \"" << group << "\"\n";
                        }
                    }
                }

                roomGroupsByTeacherSubject[teacherID][subjectID] = ids;
            }
        }

        for (int index = 0; index < classes.size(); index++) {
            classNameByID[teachers.size() + index + 1] = classes[index];
            IDByClassName[classes[index]] = teachers.size() + index + 1;
        }

        hardsById.assign(settings["subjects"].size() + 1, 0);

        for (int index = 0; index < settings["subjects"].size(); index++) {
            hardsById[index + 1] = hards[settings["subjects"][index][0]];
        }

        if (settings.contains("capacityDaysByHard")) {
            auto values = settings["capacityDaysByHard"];

            for (int day = 0; day < min(int(values.size()), JOB_WEEK_LENGTH); day++) {
                capacityDaysByHard[day] = values[day];
            }
        }

        classShiftOffset.assign(teachers.size() + classes.size() + 1, 0);

        for (int index = 0; index < classes.size(); index++) {
            classShiftOffset[teachers.size() + index + 1] = classShifts[index] * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;
        }

        classesByShift.assign(NUMBER_OF_SHIFTS, vector<int>());

        for (int index = 0; index < classes.size(); index++) {
            int clsID = teachers.size() + index + 1;

            classesByShift[classShifts[index]].push_back(clsID);
        }

        subjectHoursByClass.assign(teachers.size() + classes.size() + 1, vector<int>(settings["subjects"].size() + 1, 0));

        for (int index = 0; index < classes.size(); index++) {
            int clsID = teachers.size() + index + 1;

            for (auto& lessonEntry : lessons[classes[index]]) {
                string subject = lessonEntry["subject"].get<string>();

                int hours = lessonEntry["hours"].get<int>();

                if (IDBySubjectName.count(subject)) {
                    subjectHoursByClass[clsID][IDBySubjectName[subject]] = hours;
                }
            }
        }

        for (auto& [cls, items] : settings["constants"].items()) {
            if (!IDByClassName.count(cls)) {
                continue;
            }

            if (!items.is_object()) {
                continue;
            }

            for (auto& [key, value] : items.items()) {
                int day = -1, lesson = -1;

                if (sscanf(key.c_str(), "%d-%d", &day, &lesson) != 2) {
                    cout << "[WARNING] constants: bad key \"" << key << "\" for " << cls << "\n";

                    continue;
                }

                if (day < 0 || day >= JOB_WEEK_LENGTH || lesson < 0 || lesson >= MAX_LESSON_IN_DAY) {
                    cout << "[WARNING] constants: key \"" << key << "\" out of range for " << cls << "\n";

                    continue;
                }

                vector<string> subjectNames;

                if (value.is_string() && value.size()) {
                    subjectNames.push_back(value.get<string>());

                } else if (value.is_array()) {
                    for (auto& element : value) {
                        if (element.is_string() && element.size()) {
                            subjectNames.push_back(element.get<string>());
                        }
                    }

                } else {
                    continue;
                }

                int slot = classShiftOffset[IDByClassName[cls]] + day * MAX_LESSON_IN_DAY + lesson;

                set<string> seen;

                for (const string& subject : subjectNames) {
                    if (subject.empty() || subject == "-") {
                        continue;
                    }

                    if (!IDBySubjectName.count(subject)) {
                        cout << "[WARNING] constants: unknown subject \"" << subject << "\" for " << cls << "\n";

                        continue;
                    }

                    if (!seen.insert(subject).second) {
                        cout << "[WARNING] constants: duplicate subject \"" << subject << "\" in " << key << " for " << cls << "\n";

                        continue;
                    }

                    constants.push_back(Constant{IDByClassName[cls], slot, IDBySubjectName[subject]});
                }
            }
        }

        if (settings.contains("blocked") && settings["blocked"].is_object()) {
            for (auto& [cls, items] : settings["blocked"].items()) {
                if (!IDByClassName.count(cls) || !items.is_array()) {
                    continue;
                }

                for (auto& value : items) {
                    int day = -1, lesson = -1;

                    if (!value.is_string() || sscanf(value.get<string>().c_str(), "%d-%d", &day, &lesson) != 2) {
                        cout << "[WARNING] blocked: bad key for " << cls << "\n";

                        continue;
                    }

                    if (day < 0 || day >= JOB_WEEK_LENGTH || lesson < 0 || lesson >= MAX_LESSON_IN_DAY) {
                        cout << "[WARNING] blocked: key \"" << value.get<string>() << "\" out of range for " << cls << "\n";

                        continue;
                    }

                    int slot = classShiftOffset[IDByClassName[cls]] + day * MAX_LESSON_IN_DAY + lesson;

                    blocked.push_back(Constant{IDByClassName[cls], slot, 0});
                }
            }
        }

        groups.assign(teachers.size() + classes.size() + 1, vector<vector<int>>());

        for (auto& [cls, group] : settings["groups"].items()) {
            if (!IDByClassName.count(cls)) {
                continue;
            }

            groups[IDByClassName[cls]] = vector<vector<int>>();

            if (group.size() == 0) {
                vector<int> temp;

                for (auto entry : settings["subjects"]) {
                    temp.push_back(IDBySubjectName[entry[0]]);
                }

                groups[IDByClassName[cls]].push_back(temp);

            } else {
                for (auto& [_, subjects] : group.items()) {
                    vector<int> temp;

                    for (auto subject : subjects) {
                        temp.push_back(IDBySubjectName[subject]);
                    }

                    groups[IDByClassName[cls]].push_back(temp);
                }
            }
        }

        for (auto cls : classes) {
            if (settings["groups"].count(cls)) {
                continue;
            }

            groups[IDByClassName[cls]] = vector<vector<int>>();

            vector<int> temp;

            for (auto entry : settings["subjects"]) {
                temp.push_back(IDBySubjectName[entry[0]]);
            }

            groups[IDByClassName[cls]].push_back(temp);
        }

        groupMaskBySubject.assign(teachers.size() + classes.size() + 1, vector<int>());

        for (auto& cls : classes) {
            groupMaskBySubject[IDByClassName[cls]].assign(settings["subjects"].size() + 1, 0);

            int groupCount = groups[IDByClassName[cls]].size();

            for (int group = 0; group < groupCount; group++) {
                for (int subjectID : groups[IDByClassName[cls]][group]) {
                    if (subjectID >= 0 && subjectID <= settings["subjects"].size()) {
                        groupMaskBySubject[IDByClassName[cls]][subjectID] |= (1 << group);
                    }
                }
            }
        }
    }
};

Data& getData() {
    static Data instance;

    return instance;
}

Data* DATA = nullptr;

struct edge {
    int id = 0, value = 0;

    edge() {}

    edge(int id_, int value_) {
        id = id_;
        value = value_;
    }
};

vector<vector<vector<edge>>> graph;

vector<vector<char>> teacherIsAllowed;
vector<vector<char>> teacherReserve;

vector<uint64_t> teacherReserveMask;

vector<vector<int>> teacherRoom;
vector<vector<int>> roomOccupant;
vector<vector<int>> teacherRoomRank;

bool roomWarnings = true;

inline bool occupied(int row, int slot) {
    return !graph[row][slot].empty();
}

struct SubjectSet {
    int values[MAX_GROUP_SUBJECTS];
    int size = 0;

    inline bool contains(int value) const {
        for (int index = 0; index < size; index++) {
            if (values[index] == value) {
                return true;
            }
        }

        return false;
    }

    inline void insert(int value) {
        if (size < MAX_GROUP_SUBJECTS && !contains(value)) {
            values[size++] = value;
        }
    }
};

vector<vector<SubjectSet>> locked;

vector<SubjectSet> bufferSubjects;

vector<int> bufferCovered;
vector<int> bufferCounter;
vector<int> bufferEnds;

vector<float> bufferHards;

vector<int> bufferTeacherLengths;

vector<vector<char>> blockedSlots;

inline bool slotBlocked(int cls, int slot) {
    return !blockedSlots.empty() && blockedSlots[cls][slot];
}

inline bool slotLocked(int cls, int slot) {
    return locked[cls][slot].size > 0 || slotBlocked(cls, slot);
}

inline bool subjectLocked(int cls, int slot, int subjectID) {
    return locked[cls][slot].contains(subjectID);
}

inline SubjectSet slotSubjects(int row, int slot) {
    SubjectSet result;

    for (edge& connection : graph[row][slot]) {
        result.insert(connection.value);
    }

    return result;
}

inline bool subjectRepeatAllowed(int cls, int subjectID) {
    const Data& data = *DATA;

    if (subjectID <= 0 || subjectID >= data.crossing.size()) {
        return true;
    }

    if (data.crossing[subjectID][subjectID]) {
        return true;
    }

    if (cls > 0 && cls < data.subjectHoursByClass.size() && subjectID < data.subjectHoursByClass[cls].size()) {
        return data.subjectHoursByClass[cls][subjectID] >= SUBJECT_MULTI_DAY_THRESHOLD;
    }

    return false;
}

inline bool subjectPairAllowed(int subjectA, int subjectB) {
    const Data& data = *DATA;

    if (subjectA <= 0 || subjectB <= 0 || subjectA >= data.crossing.size() || subjectB >= data.crossing.size()) {
        return true;
    }

    return data.crossing[subjectA][subjectB] != 0;
}

inline bool classDayConflict(int cls, int subjectID, int slot, int excludeSlot = -1) {
    if (subjectID <= 0) {
        return false;
    }

    const Data& data = *DATA;

    if (cls <= 0 || cls >= data.subjectHoursByClass.size()) {
        return false;
    }

    if (subjectID >= data.subjectHoursByClass[cls].size()) {
        return false;
    }

    const bool repeatAllowed = subjectRepeatAllowed(cls, subjectID);

    if (repeatAllowed && !data.anyCrossingForbidden) {
        return false;
    }

    int offset = data.classShiftOffset[cls];
    int base = offset + ((slot - offset) / MAX_LESSON_IN_DAY) * MAX_LESSON_IN_DAY;

    for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
        int check = base + lesson;

        for (const edge& connection : graph[cls][check]) {
            int other = connection.value;

            if (check == excludeSlot && other == subjectID) {
                continue;
            }

            if (other == subjectID) {
                if (check != slot && !repeatAllowed) {
                    return true;
                }

                continue;
            }

            if (!subjectPairAllowed(subjectID, other)) {
                return true;
            }
        }
    }

    return false;
}

inline bool classDayHasDuplicates(int cls, int slot) {
    const Data& data = *DATA;

    if (cls <= 0 || cls >= data.subjectHoursByClass.size()) {
        return false;
    }

    static vector<int> distinct;

    distinct.clear();

    int offset = data.classShiftOffset[cls];
    int base = offset + ((slot - offset) / MAX_LESSON_IN_DAY) * MAX_LESSON_IN_DAY;

    bool bad = false;

    for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
        SubjectSet subjects = slotSubjects(cls, base + lesson);

        for (int index = 0; index < subjects.size; index++) {
            int subjectID = subjects.values[index];

            if (subjectID <= 0 || subjectID >= bufferCounter.size()) {
                continue;
            }

            if (bufferCounter[subjectID]++ == 0) {
                distinct.push_back(subjectID);

            } else if (!subjectRepeatAllowed(cls, subjectID)) {
                bad = true;
            }
        }
    }

    if (!bad && data.anyCrossingForbidden) {
        for (int first = 0; first < distinct.size() && !bad; first++) {
            for (int second = first + 1; second < distinct.size(); second++) {
                if (!subjectPairAllowed(distinct[first], distinct[second])) {
                    bad = true;

                    break;
                }
            }
        }
    }

    for (int subjectID : distinct) {
        bufferCounter[subjectID] = 0;
    }

    return bad;
}

inline bool teacherShiftConflict(int teacherID, int slot) {
    if (SHIFT_CROSSING <= 0 || NUMBER_OF_SHIFTS <= 1) {
        return false;
    }

    const int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;
    const int gap = MAX_LESSON_IN_DAY - SHIFT_CROSSING;

    const int shift = slot / week;
    const int inWeek = slot % week;
    const int lesson = inWeek % MAX_LESSON_IN_DAY;

    const vector<vector<edge>>& row = graph[teacherID];

    if (shift < NUMBER_OF_SHIFTS - 1 && lesson >= gap) {
        int other = (shift + 1) * week + inWeek - gap;

        if (!row[other].empty() || teacherReserve[teacherID][other]) {
            return true;
        }
    }

    if (shift > 0 && lesson < SHIFT_CROSSING) {
        int other = (shift - 1) * week + inWeek + gap;

        if (!row[other].empty() || teacherReserve[teacherID][other]) {
            return true;
        }
    }

    return false;
}

inline bool canPlaceLesson(int cls, int slot, int subjectID, const vector<int>& teachers, int excludeSlot = -1) {
    if (slotBlocked(cls, slot)) {
        return false;
    }

    for (int teacherID : teachers) {
        if (teacherShiftConflict(teacherID, slot)) {
            return false;
        }
    }

    if (classDayConflict(cls, subjectID, slot, excludeSlot)) {
        return false;
    }

    const vector<edge>& edges = graph[cls][slot];

    if (edges.empty()) {
        return true;
    }

    const vector<int>& mask = DATA->groupMaskBySubject[cls];

    int nw = subjectID >= 0 && subjectID < mask.size() ? mask[subjectID] : 0;

    if (nw == 0) {
        return false;
    }

    int seen[MAX_GROUP_SUBJECTS];

    int count = 0;
    int covered = 0;

    for (const edge& connection : edges) {
        int subject = connection.value;

        if (subject == subjectID) {
            return false;
        }

        bool duplicate = false;

        for (int index = 0; index < count; index++) {
            if (seen[index] == subject) {
                duplicate = true;

                break;
            }
        }

        if (duplicate) {
            continue;
        }

        if (count >= MAX_GROUP_SUBJECTS) {
            return false;
        }

        seen[count++] = subject;

        int subjectMask = subject >= 0 && subject < mask.size() ? mask[subject] : 0;

        if (subjectMask == 0) {
            return false;
        }

        covered |= subjectMask;
    }

    if (covered & nw) {
        return false;
    }

    return true;
}

inline pair<int, int> findRoomForTeacherRanked(int teacherID, int subjectID, int slot) {
    const Data& data = *DATA;

    if (!data.classroomsEnable) {
        return {0, 0};
    }

    if (teacherID <= 0 || teacherID >= data.roomGroupsByTeacherSubject.size()) {
        return {0, 0};
    }

    if (subjectID <= 0 || subjectID >= data.roomGroupsByTeacherSubject[teacherID].size()) {
        return {0, 0};
    }

    const vector<int>& groups = data.roomGroupsByTeacherSubject[teacherID][subjectID];

    if (groups.empty()) {
        return {0, 0};
    }

    for (int rank = 0; rank < groups.size(); rank++) {
        int groupID = groups[rank];

        if (groupID < 0 || groupID >= data.classroomsGroups.size()) {
            continue;
        }

        for (int roomID : data.classroomsGroups[groupID]) {
            if (roomOccupant[roomID][slot] == 0) {
                return {roomID, rank};
            }
        }
    }

    return {-1, -1};
}

inline int findRoomForTeacher(int teacherID, int subjectID, int slot) {
    return findRoomForTeacherRanked(teacherID, subjectID, slot).first;
}

void assignRoom(int teacherID, int subjectID, int slot) {
    pair<int, int> found = findRoomForTeacherRanked(teacherID, subjectID, slot);

    int room = found.first;
    int rank = found.second;

    if (room > 0) {
        roomOccupant[room][slot] = teacherID;

        teacherRoom[teacherID][slot] = room;
        teacherRoomRank[teacherID][slot] = rank;

    } else if (room == -1 && roomWarnings) {
        cout << "[WARNING] no available classroom for " << teacherNameByID[teacherID] << " / " << subjectNameByID[subjectID] << " at slot " << slot << "\n";
    }
}

inline void releaseRoom(int teacherID, int slot) {
    int room = teacherRoom[teacherID][slot];

    if (room > 0) {
        roomOccupant[room][slot] = 0;

        teacherRoom[teacherID][slot] = 0;
        teacherRoomRank[teacherID][slot] = 0;
    }
}

inline bool roomAvailableExcluding(int room, int slot, const vector<int>& excluding) {
    if (room == 0) {
        return true;
    }

    int occupant = roomOccupant[room][slot];

    if (occupant == 0) {
        return true;
    }

    for (int teacherID : excluding) {
        if (teacherID == occupant) {
            return true;
        }
    }

    return false;
}

inline bool roomsSwappable(const vector<int>& teachersList, int slotA, int slotB) {
    for (int teacherID : teachersList) {
        int roomA = teacherRoom[teacherID][slotA];
        int roomB = teacherRoom[teacherID][slotB];

        if (!roomAvailableExcluding(roomA, slotB, teachersList)) {
            return false;
        }

        if (!roomAvailableExcluding(roomB, slotA, teachersList)) {
            return false;
        }
    }

    return true;
}

inline void swapRoomsGroup(const vector<int>& teachersList, int slotA, int slotB) {
    for (int teacherID : teachersList) {
        int roomA = teacherRoom[teacherID][slotA];
        int roomB = teacherRoom[teacherID][slotB];

        if (roomA) {
            roomOccupant[roomA][slotA] = 0;
        }

        if (roomB) {
            roomOccupant[roomB][slotB] = 0;
        }
    }

    for (int teacherID : teachersList) {
        swap(teacherRoom[teacherID][slotA], teacherRoom[teacherID][slotB]);
        swap(teacherRoomRank[teacherID][slotA], teacherRoomRank[teacherID][slotB]);
    }

    for (int teacherID : teachersList) {
        if (teacherRoom[teacherID][slotA]) {
            roomOccupant[teacherRoom[teacherID][slotA]][slotA] = teacherID;
        }

        if (teacherRoom[teacherID][slotB]) {
            roomOccupant[teacherRoom[teacherID][slotB]][slotB] = teacherID;
        }
    }
}

bool verifyRooms() {
    Data& data = getData();

    bool ok = true;

    for (int teacherID = 1; teacherID <= (int)data.teachers.size(); teacherID++) {
        for (int slot = 0; slot < SLOTS; slot++) {
            int room = teacherRoom[teacherID][slot];

            if (room > 0 && roomOccupant[room][slot] != teacherID) {
                cout << "[ERROR] room mismatch: teacher " << teacherNameByID[teacherID] << ", room " << classroomNameByID[room]
                     << ", slot " << slot << ", roomOccupant says " << roomOccupant[room][slot] << "\n";

                ok = false;
            }
        }
    }

    for (int room = 1; room < roomOccupant.size(); room++) {
        for (int slot = 0; slot < SLOTS; slot++) {
            int teacherID = roomOccupant[room][slot];

            if (teacherID > 0 && teacherRoom[teacherID][slot] != room) {
                cout << "[ERROR] room mismatch: room " << classroomNameByID[room] << ", slot " << slot
                     << " claims teacher " << teacherNameByID[teacherID] << " who has room " << teacherRoom[teacherID][slot] << "\n";

                ok = false;
            }
        }
    }

    return ok;
}

struct Lesson {
    int cls, base, subjectID;
    string className, subjectName;
    vector<int> ids;

    Lesson(int cls_, int base_, vector<int> ids_, int subjectID_, string className_, string subjectName_) {
        cls = cls_;
        base = base_;
        ids = ids_;
        subjectID = subjectID_;
        className = className_;
        subjectName = subjectName_;
    }
};

void placeLesson(const Lesson& item, int slot) {
    vector<edge> group;

    for (int teacherID : item.ids) {
        graph[teacherID][slot] = {edge(item.cls, item.subjectID)};
        group.push_back(edge(teacherID, item.subjectID));

        assignRoom(teacherID, item.subjectID, slot);
    }

    for (edge& connection : group) {
        graph[item.cls][slot].push_back(connection);
    }
}

struct Weights {
    inline static float equalLessons = 100;
    inline static float notEqualsLessonsCountOnDay = 100;
    inline static float lessonsEmptySlots = 250;
    inline static float daysByHard = 5;
    inline static float teacherFreeTime = 50;
    inline static float teacherSmallDay = 10;
    inline static float groupBonus = 10;
    inline static float profileGaps = 500;
    inline static float classroomPriority = 50;
    inline static float teacherLessonLimit = 25;

    static void init(const json& data) {
        equalLessons = data.value("equalLessons", equalLessons);
        notEqualsLessonsCountOnDay = data.value("notEqualsLessonsCountOnDay", notEqualsLessonsCountOnDay);
        lessonsEmptySlots = data.value("lessonsEmptySlots", lessonsEmptySlots);
        daysByHard = data.value("daysByHard", daysByHard);
        teacherFreeTime = data.value("teacherFreeTime", teacherFreeTime);
        teacherSmallDay = data.value("teacherSmallDay", teacherSmallDay);
        groupBonus = data.value("groupBonus", groupBonus);
        profileGaps = data.value("profileGaps", profileGaps);
        classroomPriority = data.value("classroomPriority", classroomPriority);
        teacherLessonLimit = data.value("teacherLessonLimit", teacherLessonLimit);
    }
};

inline int teacherDayGap(int teacherID, int day, int* out = nullptr) {
    const vector<vector<edge>>& row = graph[teacherID];

    const int step = MAX_LESSON_IN_DAY - max(0, SHIFT_CROSSING);
    const int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

    uint64_t used = 0;

    for (int shift = 0; shift < NUMBER_OF_SHIFTS; shift++) {
        const vector<edge>* cell = &row[shift * week + day * MAX_LESSON_IN_DAY];

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            if (!cell[lesson].empty()) {
                used |= 1ULL << (shift * step + lesson);
            }
        }
    }

    used |= teacherReserveMask[(size_t) teacherID * JOB_WEEK_LENGTH + day];

    if (out) {
        *out = __builtin_popcountll(used);
    }

    if (used == 0) {
        return 0;
    }

    const int first = __builtin_ctzll(used);
    const int last = 63 - __builtin_clzll(used);

    const uint64_t range = (2ULL << last) - (1ULL << first);

    return __builtin_popcountll(range & ~used);
}

inline int teacherDayLessons(const vector<vector<edge>>& row, int day) {
    int count = 0;

    for (int shift = 0; shift < NUMBER_OF_SHIFTS; shift++) {
        int base = shift * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY + day * MAX_LESSON_IN_DAY;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            if (!row[base + lesson].empty()) {
                count += 1;
            }
        }
    }

    return count;
}

inline int teacherDayLoad(int teacherID, int day) {
    const vector<vector<edge>>& row = graph[teacherID];

    int count = 0;

    for (int shift = 0; shift < NUMBER_OF_SHIFTS; shift++) {
        int base = shift * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY + day * MAX_LESSON_IN_DAY;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            if (!row[base + lesson].empty() || teacherReserve[teacherID][base + lesson]) {
                count += 1;
            }
        }
    }

    return count;
}

float lastTeacherGapCost = 0;

class Functions {
public:
    static float equalLessons(int cls, int day) {
        const Data& data = *DATA;

        int base = data.classShiftOffset[cls] + day * MAX_LESSON_IN_DAY;

        float value = 0;

        for (int slotA = base; slotA < base + MAX_LESSON_IN_DAY; slotA++) {
            for (int slotB = slotA + 1; slotB < base + MAX_LESSON_IN_DAY; slotB++) {
                SubjectSet subjectsA = slotSubjects(cls, slotA);
                SubjectSet subjectsB = slotSubjects(cls, slotB);

                for (int index = 0; index < subjectsA.size; index++) {
                    if (subjectsB.contains(subjectsA.values[index])) {
                        value += 1;
                    }
                }
            }
        }

        return Weights::equalLessons * value;
    }

    static float notEqualsLessonsCountOnDay(int cls) {
        const Data& data = *DATA;

        int offset = data.classShiftOffset[cls];

        vector<int> lengths(JOB_WEEK_LENGTH, 0);

        float avr = 1;

        for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
            int base = offset + day * MAX_LESSON_IN_DAY;
            int last = 0;

            for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                if (occupied(cls, base + lesson)) {
                    last = lesson;
                }
            }

            lengths[day] = last;

            avr *= last;
        }

        avr = pow(avr, 1 / static_cast<float>(JOB_WEEK_LENGTH));

        float value = 0;

        for (auto length : lengths) {
            value += (length - avr) * (length - avr);
        }

        return Weights::notEqualsLessonsCountOnDay * value;
    }

    static float lessonsEmptySlots(int cls, int day) {
        const Data& data = *DATA;

        int base = data.classShiftOffset[cls] + day * MAX_LESSON_IN_DAY;

        float value = 0;

        int empty = 0;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            if (occupied(cls, base + lesson)) {
                value += empty;

                empty = 0;

            } else {
                empty += 1;
            }
        }

        return Weights::lessonsEmptySlots * value;
    }

    static float profileGaps(int cls, int day) {
        const Data& data = *DATA;

        int count = data.groups[cls].size();

        if (count <= 1) {
            return 0;
        }

        const vector<int>& mask = data.groupMaskBySubject[cls];

        int base = data.classShiftOffset[cls] + day * MAX_LESSON_IN_DAY;

        float value = 0;

        for (int group = 0; group < count; group++) {
            int bit = 1 << group;

            int gap = 0;

            for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                SubjectSet subjects = slotSubjects(cls, base + lesson);

                int covered = 0;

                for (int index = 0; index < subjects.size; index++) {
                    int subjectID = subjects.values[index];

                    if (subjectID >= 0 && subjectID < mask.size()) {
                        covered |= mask[subjectID];
                    }
                }

                if (covered & bit) {
                    value += gap;

                    gap = 0;

                } else {
                    gap += 1;
                }
            }
        }

        return Weights::profileGaps * value;
    }

    static float daysByHard(int cls) {
        const Data& data = *DATA;

        int offset = data.classShiftOffset[cls];

        vector<float> hardByDay(JOB_WEEK_LENGTH, 0);

        float sum = 0;

        for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
            int base = offset + day * MAX_LESSON_IN_DAY;

            for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                SubjectSet subjects = slotSubjects(cls, base + lesson);

                float current = 0;

                for (int index = 0; index < subjects.size; index++) {
                    current += data.hardsById[subjects.values[index]];
                }

                hardByDay[day] += current / max(1, subjects.size) * (static_cast<float>(lesson + 1) / MAX_LESSON_IN_DAY + 1);
            }

            hardByDay[day] /= data.capacityDaysByHard[day % data.capacityDaysByHard.size()];

            sum += hardByDay[day];
        }

        float avr = sum / JOB_WEEK_LENGTH;

        float value = 0;

        for (auto hard : hardByDay) {
            value += abs(avr - hard);
        }

        return Weights::daysByHard * value;
    }

    static float groupBonus(int cls, int day) {
        const Data& data = *DATA;

        int base = data.classShiftOffset[cls] + day * MAX_LESSON_IN_DAY;

        float value = 0;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            SubjectSet subjects = slotSubjects(cls, base + lesson);

            if (subjects.size >= 2) {
                value += subjects.size * (subjects.size - 1) / 2.0;
            }
        }

        return -Weights::groupBonus * value;
    }

    static float teacherFreeTime(int teacherID) {
        float value = 0;

        const vector<vector<edge>>& row = graph[teacherID];

        fill(bufferTeacherLengths.begin(), bufferTeacherLengths.end(), 0);

        for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
            int gap = teacherDayGap(teacherID, day);

            bufferTeacherLengths[day] = teacherDayLessons(row, day);

            value += Weights::teacherFreeTime * static_cast<float>(gap * gap);
        }

        lastTeacherGapCost = value;

        for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
            value += Weights::teacherLessonLimit * max(0, bufferTeacherLengths[day] - TEACHER_MAX_LESSONS);

            if (bufferTeacherLengths[day] > 0) {
                int difference = max(0, TEACHER_SMALL_DAY - bufferTeacherLengths[day]);

                value += Weights::teacherSmallDay * static_cast<float>(difference * difference);
            }
        }

        return value;
    }

    static float classroomPriority(int teacherID) {
        float value = 0;

        for (int slot = 0; slot < SLOTS; slot++) {
            if (teacherRoom[teacherID][slot] > 0) {
                value += teacherRoomRank[teacherID][slot];
            }
        }

        return Weights::classroomPriority * value;
    }
};

const int FUNCTIONS_ARGUMENTS_COUNT = 6;

vector<float> getClassPoint(int cls) {
    vector<float> answer(FUNCTIONS_ARGUMENTS_COUNT, 0);

    for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
        answer[0] += Functions::equalLessons(cls, day);
        answer[2] += Functions::lessonsEmptySlots(cls, day);
        answer[4] += Functions::groupBonus(cls, day);
        answer[5] += Functions::profileGaps(cls, day);
    }

    answer[1] += Functions::notEqualsLessonsCountOnDay(cls);
    answer[3] += Functions::daysByHard(cls);

    return answer;
}

vector<float> getClassPoint() {
    const Data& data = *DATA;

    vector<float> answer(FUNCTIONS_ARGUMENTS_COUNT, 0);

    for (int cls = data.teachers.size() + 1; cls < data.teachers.size() + data.classes.size() + 1; cls++) {
        vector<float> temp = getClassPoint(cls);

        for (int index = 0; index < FUNCTIONS_ARGUMENTS_COUNT; index++) {
            answer[index] += temp[index];
        }
    }

    return answer;
}

float TEACHER_FAIR = 100;

const int PRINT_ARGUMENTS_COUNT = 10;

vector<float> getTeacherPoint(int teacherID) {
    vector<float> answer(4, 0);

    for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
        int gap = teacherDayGap(teacherID, day);
        int lessons = teacherDayLessons(graph[teacherID], day);

        answer[0] += Weights::teacherFreeTime * static_cast<float>(gap * gap);

        if (lessons > 0) {
            int difference = max(0, TEACHER_SMALL_DAY - lessons);

            answer[1] += Weights::teacherSmallDay * static_cast<float>(difference * difference);
        }

        answer[2] += Weights::teacherLessonLimit * max(0, lessons - TEACHER_MAX_LESSONS);
    }

    answer[3] = Functions::classroomPriority(teacherID);

    return answer;
}

vector<float> getPrintPoint() {
    const Data& data = *DATA;

    vector<float> classPoint = getClassPoint();

    vector<float> teacherPoint(4, 0);

    for (int teacherID = 1; teacherID <= (int) data.teachers.size(); teacherID++) {
        vector<float> temp = getTeacherPoint(teacherID);

        for (int index = 0; index < 4; index++) {
            teacherPoint[index] += temp[index];
        }
    }

    vector<float> answer(PRINT_ARGUMENTS_COUNT, 0);

    answer[0]  = classPoint[0];
    answer[1]  = classPoint[1];
    answer[2]  = classPoint[2];
    answer[3]  = classPoint[3];
    answer[4]  = teacherPoint[0];
    answer[5]  = teacherPoint[1];
    answer[6]  = classPoint[4];
    answer[7]  = classPoint[5];
    answer[8]  = teacherPoint[3];
    answer[9]  = teacherPoint[2];

    return answer;
}

float getClassTotal(int cls) {
    const Data& data = *DATA;

    const int offset = data.classShiftOffset[cls];

    const vector<int>& mask = data.groupMaskBySubject[cls];

    const vector<vector<edge>>& row = graph[cls];

    float answer = 0;

    float sumEnd = 0;
    float sumHard = 0;

    for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
        const int base = offset + day * MAX_LESSON_IN_DAY;

        float equal = 0;
        float empty = 0;
        float bonus = 0;
        float hard = 0;

        int emptyRun = 0;
        int last = 0;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            SubjectSet& subjects = bufferSubjects[lesson];

            subjects.size = 0;

            for (const edge& connection : row[base + lesson]) {
                subjects.insert(connection.value);
            }

            if (subjects.size == 0) {
                emptyRun += 1;

                bufferCovered[lesson] = 0;

                continue;
            }

            last = lesson;

            empty += emptyRun;
            emptyRun = 0;

            float current = 0;
            int covered = 0;

            for (int index = 0; index < subjects.size; index++) {
                int subjectID = subjects.values[index];

                current += data.hardsById[subjectID];

                equal += bufferCounter[subjectID]++;

                if (subjectID >= 0 && subjectID < mask.size()) {
                    covered |= mask[subjectID];
                }
            }

            bufferCovered[lesson] = covered;

            hard += current / subjects.size * (static_cast<float>(lesson + 1) / MAX_LESSON_IN_DAY + 1);

            if (subjects.size >= 2) {
                bonus += subjects.size * (subjects.size - 1) / 2.0;
            }
        }

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            for (int index = 0; index < bufferSubjects[lesson].size; index++) {
                bufferCounter[bufferSubjects[lesson].values[index]] = 0;
            }
        }

        float gaps = 0;

        if (data.groups[cls].size() > 1) {
            for (int group = 0; group < data.groups[cls].size(); group++) {
                int bit = 1 << group;

                int gap = 0;

                for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                    if (bufferCovered[lesson] & bit) {
                        gaps += gap;

                        gap = 0;

                    } else {
                        gap += 1;
                    }
                }
            }
        }

        answer += Weights::equalLessons * equal;
        answer += Weights::lessonsEmptySlots * empty;
        answer -= Weights::groupBonus * bonus;
        answer += Weights::profileGaps * gaps;

        hard /= data.capacityDaysByHard[day % (data.capacityDaysByHard.size())];

        bufferHards[day] = hard;
        bufferEnds[day] = last;

        sumHard += hard;
        sumEnd += last;
    }

    float avr = sumEnd / JOB_WEEK_LENGTH;

    float value = 0;

    for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
        float diff = bufferEnds[day] - avr;

        value += diff * diff;
    }

    answer += Weights::notEqualsLessonsCountOnDay * value;

    float averageHard = sumHard / JOB_WEEK_LENGTH;

    value = 0;

    for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
        value += abs(averageHard - bufferHards[day]);
    }

    answer += Weights::daysByHard * value;

    return answer;
}

double getClassTotal() {
    Data& data = getData();

    double answer = 0;

    for (int cls = data.teachers.size() + 1; cls < data.teachers.size() + data.classes.size() + 1; cls++) {
        answer += getClassTotal(cls);
    }

    return answer;
}

long long calibrate = 0;
double calibrateSum = 0;

bool calibrating = false;

inline bool accept(float delta, float temperature) {
    if (delta <= 0) {
        return true;
    }

    if (calibrating) {
        calibrateSum += delta;

        calibrate++;
    }

    float ratio = delta / temperature;

    if (ratio > 16.2f) {
        return false;
    }

    return rand01() < expf(-ratio);
}

float teacherGaps(int teacherID) {
    float value = 0;

    for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
        int gap = teacherDayGap(teacherID, day);

        value += Weights::teacherFreeTime * static_cast<float>(gap * gap);
    }

    return value;
}

inline float teacherCost(int teacherID) {
    return Functions::teacherFreeTime(teacherID) + lastTeacherGapCost * lastTeacherGapCost / TEACHER_FAIR;
}

vector<float> classCostCache, teacherCostCache;

namespace kempe {
    struct Unit {
        int cls = 0, from = 0, subject = 0;
        vector<int> ids;
    };

    struct Start {
        int A = -1, B = -1, cls = 0, subject = 0;
    };

    struct Stats {
        long long tried[3] = {0, 0, 0}, built[3] = {0, 0, 0}, valid[3] = {0, 0, 0}, accepted[3] = {0, 0, 0}, improved[3] = {0, 0, 0};
    };

    Stats stats;

    int MAX_UNITS = 24;

    inline bool pairCompatible(int cls, int subjectA, int subjectB) {
        if (subjectA == subjectB) {
            return false;
        }

        const vector<int>& mask = DATA->groupMaskBySubject[cls];

        int maskA = (subjectA >= 0 && subjectA < mask.size()) ? mask[subjectA] : 0;
        int maskB = (subjectB >= 0 && subjectB < mask.size()) ? mask[subjectB] : 0;

        return maskA != 0 && maskB != 0 && (maskA & maskB) == 0;
    }

    bool build(int A, int B, int startCls, int startSubject, vector<Unit>& chain) {
        chain.clear();

        auto add = [&](int cls, int slot, int subject) -> bool {
            for (const Unit& existing : chain) {
                if (existing.cls == cls && existing.from == slot && existing.subject == subject) {
                    return true;
                }
            }

            Unit unit;

            unit.cls = cls;
            unit.from = slot;
            unit.subject = subject;

            for (const edge& connection : graph[cls][slot]) {
                if (connection.value == subject) {
                    unit.ids.push_back(connection.id);
                }
            }

            if (unit.ids.empty()) {
                return false;
            }

            chain.push_back(unit);

            return true;
        };

        if (!add(startCls, A, startSubject)) {
            return false;
        }

        for (size_t index = 0; index < chain.size(); index++) {
            if (chain.size() > MAX_UNITS) {
                return false;
            }

            Unit chainUnit = chain[index];

            int oppositeSlot = (chainUnit.from == A) ? B : A;

            if (subjectLocked(chainUnit.cls, chainUnit.from, chainUnit.subject)) {
                return false;
            }

            if (slotBlocked(chainUnit.cls, oppositeSlot)) {
                return false;
            }

            for (int id : chainUnit.ids) {
                if (!teacherIsAllowed[id][oppositeSlot] || teacherShiftConflict(id, oppositeSlot)) {
                    return false;
                }

                if (!graph[id][oppositeSlot].empty()) {
                    int otherCls = graph[id][oppositeSlot][0].id;
                    int otherSubject = graph[id][oppositeSlot][0].value;

                    if (!add(otherCls, oppositeSlot, otherSubject)) {
                        return false;
                    }
                }
            }

            SubjectSet subjects = slotSubjects(chainUnit.cls, oppositeSlot);

            for (int subjectIndex = 0; subjectIndex < subjects.size; subjectIndex++) {
                if (!pairCompatible(chainUnit.cls, chainUnit.subject, subjects.values[subjectIndex])) {
                    if (!add(chainUnit.cls, oppositeSlot, subjects.values[subjectIndex])) {
                        return false;
                    }
                }
            }
        }

        return chain.size() <= MAX_UNITS;
    }

    inline int shiftForDay(int teacherID, int shift, int day) {
        int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        int bestShift = -1, bestCount = INT_MAX;

        for (int candidateShift = 0; candidateShift < NUMBER_OF_SHIFTS; candidateShift++) {
            int currentShift = (candidateShift == 0) ? shift : (candidateShift <= shift ? candidateShift - 1 : candidateShift);

            int count = 0;

            for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                if (!graph[teacherID][currentShift * week + day * MAX_LESSON_IN_DAY + lesson].empty()) {
                    count++;
                }
            }

            if (candidateShift == 0 && count > 0) {
                return shift;
            }

            if (count > 0 && count < bestCount) {
                bestCount = count;

                bestShift = currentShift;
            }
        }

        return bestShift;
    }

    bool pickSmallDay(int teacherID, int shift, int& slotA, int& slotB) {
        int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        vector<int> dailyLessons(JOB_WEEK_LENGTH, 0);
        vector<int> smallDays;

        for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
            dailyLessons[day] = teacherDayLessons(graph[teacherID], day);

            if (dailyLessons[day] == 0) {
                continue;
            }

            if (dailyLessons[day] < TEACHER_SMALL_DAY || teacherDayGap(teacherID, day) > 0) {
                smallDays.push_back(day);
            }
        }

        if (smallDays.empty()) {
            return false;
        }

        int firstDay = smallDays[randint(0, smallDays.size() - 1)];

        int chosenShift = shiftForDay(teacherID, shift, firstDay);

        if (chosenShift < 0) {
            return false;
        }

        vector<int> lessonSlots;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            int slot = chosenShift * week + firstDay * MAX_LESSON_IN_DAY + lesson;

            if (!graph[teacherID][slot].empty()) {
                lessonSlots.push_back(slot);
            }
        }

        if (lessonSlots.empty()) {
            return false;
        }

        slotA = lessonSlots[randint(0, lessonSlots.size() - 1)];

        vector<int> candidates;

        for (int secondDay = 0; secondDay < JOB_WEEK_LENGTH; secondDay++) {
            if (secondDay == firstDay || dailyLessons[secondDay] == 0) {
                continue;
            }

            int base = chosenShift * week + secondDay * MAX_LESSON_IN_DAY;

            int first = -1, last = -1;

            for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                if (!graph[teacherID][base + lesson].empty() || teacherReserve[teacherID][base + lesson]) {
                    if (first == -1) {
                        first = lesson;
                    }

                    last = lesson;
                }
            }

            if (first == -1) {
                continue;
            }

            for (int lesson = first; lesson <= last; lesson++) {
                if (graph[teacherID][base + lesson].empty() && !teacherReserve[teacherID][base + lesson]) {
                    candidates.push_back(base + lesson);
                }
            }

            if (first > 0) {
                candidates.push_back(base + first - 1);
            }

            if (last < MAX_LESSON_IN_DAY - 1) {
                candidates.push_back(base + last + 1);
            }
        }

        if (candidates.empty()) {
            return false;
        }

        slotB = candidates[randint(0, candidates.size() - 1)];

        return slotA != slotB;
    }

    bool pickWindow(int teacherID, int shift, int& slotA, int& slotB) {
        int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        int day = randint(0, JOB_WEEK_LENGTH - 1);
        int base = shift * week + day * MAX_LESSON_IN_DAY;

        int first = -1, last = -1, count = 0;

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            bool real = !graph[teacherID][base + lesson].empty();

            if (real || teacherReserve[teacherID][base + lesson]) {
                if (first == -1) {
                    first = lesson;
                }

                last = lesson;
            }

            if (real) {
                count++;
            }
        }

        if (count == 0) {
            return false;
        }

        static vector<int> gapSlots;

        gapSlots.clear();

        for (int lesson = first; lesson <= last; lesson++) {
            if (graph[teacherID][base + lesson].empty() && !teacherReserve[teacherID][base + lesson]) {
                gapSlots.push_back(base + lesson);
            }
        }

        if (gapSlots.empty()) {
            return false;
        }

        slotB = gapSlots[randint(0, gapSlots.size() - 1)];

        static vector<int> realSlots, endSlots;

        realSlots.clear();
        endSlots.clear();

        for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
            if (!graph[teacherID][base + lesson].empty()) {
                realSlots.push_back(base + lesson);
            }
        }

        if (!graph[teacherID][base + first].empty()) {
            endSlots.push_back(base + first);
        }

        if (last != first && !graph[teacherID][base + last].empty()) {
            endSlots.push_back(base + last);
        }

        if (!endSlots.empty() && randint(1, 10) <= 7) {
            slotA = endSlots[randint(0, endSlots.size() - 1)];

        } else {
            slotA = realSlots[randint(0, realSlots.size() - 1)];
        }

        return true;
    }

    inline bool pickTeacher(int kind, int teacher, int sh, Start& k) {
        bool found = (kind == 1) ? pickWindow(teacher, sh, k.A, k.B) : pickSmallDay(teacher, sh, k.A, k.B);

        if (!found) {
            return false;
        }

        k.cls = graph[teacher][k.A][0].id;
        k.subject = graph[teacher][k.A][0].value;

        return true;
    }

    inline bool pickRandom(int sh, Start& k) {
        const vector<int>& shiftClasses = DATA->classesByShift[sh];

        if (shiftClasses.empty()) {
            return false;
        }

        int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;
        int offset = sh * week;

        int cls = shiftClasses[randint(0, shiftClasses.size() - 1)];

        k.A = offset + randint(0, week - 1);

        if (!occupied(cls, k.A)) {
            return false;
        }

        SubjectSet subjects = slotSubjects(cls, k.A);

        k.cls = cls;
        k.subject = subjects.values[randint(0, subjects.size - 1)];

        if (randint(0, 1)) {
            k.B = k.A - k.A % MAX_LESSON_IN_DAY + randint(0, MAX_LESSON_IN_DAY - 1);

        } else {
            k.B = offset + randint(0, week - 1);
        }

        return k.A != k.B;
    }
}

double temperature = 100;
double total = 0;

int moves = 0;

vector<int> involved, teachers1, teachers2, groupCandidates, emptyCandidates, savedRooms, savedRanks;
vector<edge> moving;

inline bool has(const vector<int>& values, int target) {
    return find(values.begin(), values.end(), target) != values.end();
}

namespace move {
    void intraClassSlotSwap() {
        const Data& data = *DATA;

        int shift = randint(0, NUMBER_OF_SHIFTS - 1);

        if (data.classesByShift[shift].empty()) {
            return;
        }

        auto& shiftClasses = data.classesByShift[shift];

        int cls = shiftClasses[randint(0, shiftClasses.size() - 1)];
        int off = shift * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        int slotA = off + randint(0, JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY - 1);
        int slotB = off + randint(0, JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY - 1);

        if (slotA == slotB) {
            return;
        }

        if (slotLocked(cls, slotA) || slotLocked(cls, slotB)) {
            return;
        }

        vector<edge>& groupA = graph[cls][slotA];
        vector<edge>& groupB = graph[cls][slotB];

        if (groupA.empty() && groupB.empty()) {
            return;
        }

        for (auto& connection : groupA) {
            if (!teacherIsAllowed[connection.id][slotB] || teacherShiftConflict(connection.id, slotB)) {
                return;
            }

            if (occupied(connection.id, slotB)) {
                bool flag = false;

                for (auto& other : groupB) {
                    if (other.id == connection.id) {
                        flag = true;
                        break;
                    }
                }

                if (!flag) {
                    return;
                }
            }
        }

        for (auto& connection : groupB) {
            if (!teacherIsAllowed[connection.id][slotA] || teacherShiftConflict(connection.id, slotA)) {
                return;
            }

            if (occupied(connection.id, slotA)) {
                bool flag = false;

                for (auto& other : groupA) {
                    if (other.id == connection.id) {
                        flag = true;
                        break;
                    }
                }

                if (!flag) {
                    return;
                }
            }
        }

        involved.clear();

        for (auto& connection : groupA) {
            involved.push_back(connection.id);
        }

        for (auto& connection : groupB) {
            bool flag = false;

            for (auto& other : groupA) {
                if (other.id == connection.id) {
                    flag = true;
                }
            }

            if (flag) {
                continue;
            }

            involved.push_back(connection.id);
        }

        if (!roomsSwappable(involved, slotA, slotB)) {
            return;
        }

        float before = classCostCache[cls];

        for (int teacherID : involved) {
            before += teacherCostCache[teacherID];
        }

        auto swapper = [&]() {
            for (int teacherID : involved) {
                swap(graph[teacherID][slotA], graph[teacherID][slotB]);
            }

            swapRoomsGroup(involved, slotA, slotB);

            swap(graph[cls][slotA], graph[cls][slotB]);
        };

        moves++;

        swapper();

        bool hard = false;

        if ((slotA - off) / MAX_LESSON_IN_DAY != (slotB - off) / MAX_LESSON_IN_DAY) {
            hard = classDayHasDuplicates(cls, slotA) || classDayHasDuplicates(cls, slotB);
        }

        if (hard) {
            swapper();

            return;
        }

        static vector<float> newTeacherCosts;

        newTeacherCosts.clear();

        float newClassCost = getClassTotal(cls);
        float after = newClassCost;

        for (int teacherID : involved) {
            float cost = teacherCost(teacherID);

            newTeacherCosts.push_back(cost);

            after += cost;
        }

        float delta = after - before;

        if (accept(delta, temperature)) {
            total += delta;

            classCostCache[cls] = newClassCost;

            for (size_t index = 0; index < involved.size(); index++) {
                teacherCostCache[involved[index]] = newTeacherCosts[index];
            }

        } else {
            swapper();
        }
    }

    void interClassSlotSwap() {
        const Data& data = *DATA;

        int shift = randint(0, NUMBER_OF_SHIFTS - 1);

        if (data.classesByShift[shift].size() < 2) {
            return;
        }

        auto& shiftClasses = data.classesByShift[shift];

        int cls1 = shiftClasses[randint(0, shiftClasses.size() - 1)];
        int cls2 = shiftClasses[randint(0, shiftClasses.size() - 1)];

        if (cls1 == cls2) {
            return;
        }

        int off = shift * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        int color1 = off + randint(0, JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY - 1);
        int color2 = off + randint(0, JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY - 1);

        if (color1 == color2) {
            return;
        }

        if (slotLocked(cls1, color1) || slotLocked(cls2, color2) ||
            slotLocked(cls1, color2) || slotLocked(cls2, color1)) {
            return;
        }

        vector<edge>& group1 = graph[cls1][color1];
        vector<edge>& group2 = graph[cls2][color2];

        if (group1.empty() && group2.empty()) {
            return;
        }

        if ((group1.empty() || group2.empty()) && randint(1, 3) != 1) {
            return;
        }

        if (occupied(cls1, color2) || occupied(cls2, color1)) {
            return;
        }

        teachers1.clear();
        teachers2.clear();

        for (auto& connection : group1) {
            if (!has(teachers1, connection.id)) {
                teachers1.push_back(connection.id);
            }
        }

        for (auto& connection : group2) {
            if (!has(teachers2, connection.id)) {
                teachers2.push_back(connection.id);
            }
        }

        for (int teacherID : teachers1) {
            if (!teacherIsAllowed[teacherID][color2] || teacherShiftConflict(teacherID, color2)) {
                return;
            }

            if (occupied(teacherID, color2) && !has(teachers2, teacherID)) {
                return;
            }
        }

        for (int teacherID : teachers2) {
            if (!teacherIsAllowed[teacherID][color1] || teacherShiftConflict(teacherID, color1)) {
                return;
            }

            if (occupied(teacherID, color1) && !has(teachers1, teacherID)) {
                return;
            }
        }

        involved = teachers1;

        for (int teacherID : teachers2) {
            if (!has(teachers1, teacherID)) {
                involved.push_back(teacherID);
            }
        }

        if (!roomsSwappable(involved, color1, color2)) {
            return;
        }

        float before = classCostCache[cls1] + classCostCache[cls2];

        for (int teacherID : involved) {
            before += teacherCostCache[teacherID];
        }

        auto swapper = [&]() {
            for (int teacherID : involved) {
                swap(graph[teacherID][color1], graph[teacherID][color2]);
            }

            swapRoomsGroup(involved, color1, color2);

            swap(graph[cls1][color1], graph[cls1][color2]);
            swap(graph[cls2][color1], graph[cls2][color2]);
        };

        moves++;

        swapper();

        bool hard = false;

        if ((color1 - off) / MAX_LESSON_IN_DAY != (color2 - off) / MAX_LESSON_IN_DAY) {
            hard = classDayHasDuplicates(cls1, color1) || classDayHasDuplicates(cls1, color2) ||
                   classDayHasDuplicates(cls2, color1) || classDayHasDuplicates(cls2, color2);
        }

        if (hard) {
            swapper();

            return;
        }

        static vector<float> newTeacherCosts;

        newTeacherCosts.clear();

        float newCost1 = getClassTotal(cls1);
        float newCost2 = getClassTotal(cls2);

        float after = newCost1 + newCost2;

        for (int teacherID : involved) {
            float cost = teacherCost(teacherID);

            newTeacherCosts.push_back(cost);

            after += cost;
        }

        float delta = after - before;

        if (accept(delta, temperature)) {
            total += delta;

            classCostCache[cls1] = newCost1;
            classCostCache[cls2] = newCost2;

            for (size_t index = 0; index < involved.size(); index++) {
                teacherCostCache[involved[index]] = newTeacherCosts[index];
            }

        } else {
            swapper();
        }
    }

    void subjectOfClassSwap() {
        const Data& data = *DATA;

        int shift = randint(0, NUMBER_OF_SHIFTS - 1);

        if (data.classesByShift[shift].empty()) {
            return;
        }

        auto& shiftClasses = data.classesByShift[shift];

        int cls = shiftClasses[randint(0, shiftClasses.size() - 1)];

        int off = shift * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;
        int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        int slotA = off + randint(0, week - 1);

        if (!occupied(cls, slotA)) {
            return;
        }

        SubjectSet subjectsA = slotSubjects(cls, slotA);
        int subjectID = subjectsA.values[randint(0, subjectsA.size - 1)];

        if (subjectLocked(cls, slotA, subjectID)) {
            return;
        }

        involved.clear();

        for (edge& connection : graph[cls][slotA]) {
            if (connection.value == subjectID) {
                involved.push_back(connection.id);
            }
        }

        groupCandidates.clear();
        emptyCandidates.clear();

        for (int slot = off; slot < off + week; slot++) {
            if (slot == slotA) {
                continue;
            }

            bool slotOk = true;

            for (int teacherID : involved) {
                if (!teacherIsAllowed[teacherID][slot] || occupied(teacherID, slot)) {
                    slotOk = false;

                    break;
                }
            }

            if (!slotOk) {
                continue;
            }

            if (!canPlaceLesson(cls, slot, subjectID, involved, slotA)) {
                continue;
            }

            if (data.classroomsEnable) {
                for (int teacherID : involved) {
                    if (findRoomForTeacher(teacherID, subjectID, slot) == -1) {
                        slotOk = false;

                        break;
                    }
                }
            }

            if (!slotOk) {
                continue;
            }

            if (occupied(cls, slot)) {
                groupCandidates.push_back(slot);

            } else {
                emptyCandidates.push_back(slot);
            }
        }

        int slotB;

        if (!groupCandidates.empty()) {
            slotB = groupCandidates[randint(0, groupCandidates.size() - 1)];

        } else if (!emptyCandidates.empty()) {
            slotB = emptyCandidates[randint(0, emptyCandidates.size() - 1)];

        } else {
            return;
        }

        float before = classCostCache[cls];

        for (int teacherID : involved) {
            before += teacherCostCache[teacherID] + Weights::classroomPriority * teacherRoomRank[teacherID][slotA];
        }

        moving.clear();

        for (auto iterator = graph[cls][slotA].begin(); iterator != graph[cls][slotA].end(); ) {
            if (iterator->value == subjectID) {
                moving.push_back(*iterator);

                iterator = graph[cls][slotA].erase(iterator);

            } else {
                ++iterator;
            }
        }

        savedRooms.clear();
        savedRanks.clear();

        for (edge& connection : moving) {
            savedRooms.push_back(teacherRoom[connection.id][slotA]);
            savedRanks.push_back(teacherRoomRank[connection.id][slotA]);
        }

        auto applyMove = [&]() {
            for (edge& connection : moving) {
                graph[cls][slotB].push_back(edge(connection.id, subjectID));
                graph[connection.id][slotB] = {edge(cls, subjectID)};

                graph[connection.id][slotA].clear();

                releaseRoom(connection.id, slotA);
                assignRoom(connection.id, subjectID, slotB);
            }
        };

        auto revertMove = [&]() {
            for (int index = 0; index < moving.size(); index++) {
                edge& connection = moving[index];

                vector<edge>& slotBEdges = graph[cls][slotB];

                for (auto iterator = slotBEdges.begin(); iterator != slotBEdges.end(); ++iterator) {
                    if (iterator->id == connection.id && iterator->value == subjectID) {
                        slotBEdges.erase(iterator);

                        break;
                    }
                }

                graph[connection.id][slotB].clear();
                graph[connection.id][slotA] = {edge(cls, subjectID)};

                releaseRoom(connection.id, slotB);

                int room = savedRooms[index];

                if (room > 0) {
                    roomOccupant[room][slotA] = connection.id;

                    teacherRoom[connection.id][slotA] = room;
                    teacherRoomRank[connection.id][slotA] = savedRanks[index];
                }
            }

            for (edge& connection : moving) {
                graph[cls][slotA].push_back(connection);
            }
        };

        moves++;

        applyMove();

        bool hard = false;

        if ((slotA - off) / MAX_LESSON_IN_DAY != (slotB - off) / MAX_LESSON_IN_DAY) {
            hard = classDayHasDuplicates(cls, slotA) || classDayHasDuplicates(cls, slotB);
        }

        if (hard) {
            revertMove();

            return;
        }

        static vector<float> newTeacherCosts;

        newTeacherCosts.clear();

        float newClassCost = getClassTotal(cls);
        float after = newClassCost;

        for (int teacherID : involved) {
            float cost = teacherCost(teacherID);

            newTeacherCosts.push_back(cost);

            after += cost + Weights::classroomPriority * teacherRoomRank[teacherID][slotB];
        }

        float delta = after - before;

        if (accept(delta, temperature)) {
            total += delta;

            classCostCache[cls] = newClassCost;

            for (size_t index = 0; index < involved.size(); index++) {
                teacherCostCache[involved[index]] = newTeacherCosts[index];
            }

        } else {
            revertMove();
        }
    }

    void classroomReplacing() {
        const Data& data = *DATA;

        if (!data.classroomsEnable || data.teachers.empty()) {
            return;
        }

        int teacherID = randint(1, data.teachers.size());
        int slot = randint(0, SLOTS - 1);

        int room = teacherRoom[teacherID][slot];

        if (room == 0 || graph[teacherID][slot].empty()) {
            return;
        }

        int subjectID = graph[teacherID][slot][0].value;
        int rank = teacherRoomRank[teacherID][slot];

        float before = Weights::classroomPriority * rank;

        releaseRoom(teacherID, slot);
        assignRoom(teacherID, subjectID, slot);

        moves++;

        if (teacherRoom[teacherID][slot] == 0) {
            roomOccupant[room][slot] = teacherID;

            teacherRoom[teacherID][slot] = room;
            teacherRoomRank[teacherID][slot] = rank;

            return;
        }

        float after = Weights::classroomPriority * teacherRoomRank[teacherID][slot];

        float delta = after - before;

        if (delta <= 0) {
            total = total - before + after;

        } else {
            releaseRoom(teacherID, slot);

            roomOccupant[room][slot] = teacherID;

            teacherRoom[teacherID][slot] = room;
            teacherRoomRank[teacherID][slot] = rank;
        }
    }

    inline void kempeChain(int kind) {
        const Data& data = *DATA;

        static vector<int> chainTeachers, chainClasses;
        static vector<kempe::Unit> chain;
        static vector<float> newClassCosts, newTeacherCosts;

        int shift = randint(0, NUMBER_OF_SHIFTS - 1);

        if (data.classesByShift[shift].empty()) {
            return;
        }

        kempe::Start start;

        bool found = false;

        if (kind == 0) {
            found = kempe::pickRandom(shift, start);

        } else {
            if (data.teachers.empty()) {
                return;
            }

            int attempts = (kind == 2) ? 40 : 30;

            for (int attempt = 0; attempt < attempts && !found; attempt++) {
                found = kempe::pickTeacher(kind, randint(1, data.teachers.size()), shift, start);
            }
        }

        if (!found) {
            return;
        }

        const int A = start.A;
        const int B = start.B;

        kempe::stats.tried[kind]++;

        if (!kempe::build(A, B, start.cls, start.subject, chain)) {
            return;
        }

        kempe::stats.built[kind]++;

        chainTeachers.clear();
        chainClasses.clear();

        for (const kempe::Unit& unit : chain) {
            chainClasses.push_back(unit.cls);

            for (int id : unit.ids) {
                chainTeachers.push_back(id);
            }
        }

        sort(chainClasses.begin(), chainClasses.end());
        chainClasses.erase(unique(chainClasses.begin(), chainClasses.end()), chainClasses.end());

        sort(chainTeachers.begin(), chainTeachers.end());
        chainTeachers.erase(unique(chainTeachers.begin(), chainTeachers.end()), chainTeachers.end());

        if (!roomsSwappable(chainTeachers, A, B)) {
            return;
        }

        kempe::stats.valid[kind]++;

        float before = 0;

        for (int cls : chainClasses) {
            before += classCostCache[cls];
        }

        for (int teacherID : chainTeachers) {
            before += teacherCostCache[teacherID];
        }

        auto flip = [&](bool back) {
            for (const kempe::Unit& unit : chain) {
                int toSlot = (unit.from == A) ? B : A;
                int sourceSlot = back ? toSlot : unit.from;

                vector<edge>& edges = graph[unit.cls][sourceSlot];

                edges.erase(remove_if(edges.begin(), edges.end(), [&](const edge& connection) {
                    return connection.value == unit.subject;
                }), edges.end());
            }

            for (const kempe::Unit& unit : chain) {
                int toSlot = (unit.from == A) ? B : A;
                int destSlot = back ? unit.from : toSlot;

                for (int id : unit.ids) {
                    graph[unit.cls][destSlot].push_back(edge(id, unit.subject));
                }
            }

            for (int teacherID : chainTeachers) {
                swap(graph[teacherID][A], graph[teacherID][B]);
            }

            swapRoomsGroup(chainTeachers, A, B);
        };

        moves++;

        flip(false);

        if (A / MAX_LESSON_IN_DAY != B / MAX_LESSON_IN_DAY) {
            bool hard = false;

            for (int cls : chainClasses) {
                if (classDayHasDuplicates(cls, A) || classDayHasDuplicates(cls, B)) {
                    hard = true;

                    break;
                }
            }

            if (hard) {
                flip(true);

                return;
            }
        }

        newClassCosts.clear();
        newTeacherCosts.clear();

        float after = 0;

        for (int cls : chainClasses) {
            float cost = getClassTotal(cls);

            newClassCosts.push_back(cost);

            after += cost;
        }

        for (int teacherID : chainTeachers) {
            float cost = teacherCost(teacherID);

            newTeacherCosts.push_back(cost);

            after += cost;
        }

        float delta = after - before;

        if (accept(delta, temperature)) {
            total += delta;

            for (size_t index = 0; index < chainClasses.size(); index++) {
                classCostCache[chainClasses[index]] = newClassCosts[index];
            }

            for (size_t index = 0; index < chainTeachers.size(); index++) {
                teacherCostCache[chainTeachers[index]] = newTeacherCosts[index];
            }

            kempe::stats.accepted[kind]++;

            if (delta < -0.01f) {
                kempe::stats.improved[kind]++;
            }

            return;
        }

        flip(true);
    }

    void kempeChainRandom() {
        kempeChain(0);
    }

    void kempeChainTeacher() {
        kempeChain(1);
    }

    void kempeChainTeacherSmallDay() {
        kempeChain(2);
    }
}

json save() {
    Data& data = getData();

    json answer;

    for (int cls = data.teachers.size() + 1; cls < data.teachers.size() + data.classes.size() + 1; cls++) {
        string& name = classNameByID[cls];

        answer[name] = json::array();

        for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
            answer[name].push_back(json::array());

            for (int lesson = 0; lesson < MAX_LESSON_IN_DAY; lesson++) {
                int slot = data.classShiftOffset[cls] + day * MAX_LESSON_IN_DAY + lesson;

                if (!occupied(cls, slot)) {
                    answer[name][day].push_back(json{{"subject", "#"}, {"teachers", json::array()}, {"classrooms", json::array()}, {"extra", json::array()}});

                    continue;
                }

                vector<int> subjectOrder;
                map<int, vector<string>> teachersBySubject;

                for (edge& connection : graph[cls][slot]) {
                    if (!teachersBySubject.count(connection.value)) {
                        subjectOrder.push_back(connection.value);
                    }

                    teachersBySubject[connection.value].push_back(teacherNameByID[connection.id]);
                }

                auto roomsForSubject = [&](int subjectID) {
                    set<string> names;

                    for (edge& connection : graph[cls][slot]) {
                        if (connection.value != subjectID) {
                            continue;
                        }

                        int room = data.classroomsEnable ? teacherRoom[connection.id][slot] : 0;

                        if (room > 0) {
                            names.insert(classroomNameByID[room]);
                        }
                    }

                    return vector<string>(names.begin(), names.end());
                };

                json entry;

                entry["subject"] = subjectNameByID[subjectOrder[0]];
                entry["teachers"] = teachersBySubject[subjectOrder[0]];
                entry["classrooms"] = roomsForSubject(subjectOrder[0]);
                entry["extra"] = json::array();

                for (int index = 1; index < subjectOrder.size(); index++) {
                    entry["extra"].push_back(json{
                        {"subject", subjectNameByID[subjectOrder[index]]},
                        {"teachers", teachersBySubject[subjectOrder[index]]},
                        {"classrooms", roomsForSubject(subjectOrder[index])}
                    });
                }

                answer[name][day].push_back(entry);
            }
        }
    }

    return answer;
}

namespace metrics {
    inline void unit() {
        Weights::init(json{
            {"equalLessons", 1},
            {"notEqualsLessonsCountOnDay", 1},
            {"lessonsEmptySlots", 1},
            {"daysByHard", 1},
            {"teacherFreeTime", 1},
            {"teacherSmallDay", 1},
            {"groupBonus", 1},
            {"profileGaps", 1},
            {"classroomPriority", 1},
            {"teacherLessonLimit", 1}
        });
    }

    json collect(int unplaced) {
        Data& data = getData();

        unit();

        vector<double> equalLessons;
        vector<double> notEqualsLessonsCountOnDay;
        vector<double> lessonsEmptySlots;
        vector<double> daysByHard;
        vector<double> groupBonus;
        vector<double> profileGaps;

        for (int cls = data.teachers.size() + 1; cls <= data.teachers.size() + data.classes.size(); cls++) {
            vector<float> p = getClassPoint(cls);

            equalLessons.push_back(p[0]);
            notEqualsLessonsCountOnDay.push_back(p[1]);
            lessonsEmptySlots.push_back(p[2]);
            daysByHard.push_back(p[3]);
            groupBonus.push_back(-p[4]);
            profileGaps.push_back(p[5]);
        }

        vector<double> gapSum;
        vector<double> teacherFreeTimeGapSq;
        vector<double> teacherSmallDay;
        vector<double> teacherLessonLimit;
        vector<double> classroomPriority;

        for (int teacher = 1; teacher <= data.teachers.size(); teacher++) {
            double sumGap = 0, gapSq = 0, smallDaySq = 0, over = 0, rankSum = 0;

            for (int day = 0; day < JOB_WEEK_LENGTH; day++) {
                int gap  = teacherDayGap(teacher, day);
                int lessons = teacherDayLessons(graph[teacher], day);

                sumGap += gap;
                gapSq += gap * gap;

                over += max(0, lessons - TEACHER_MAX_LESSONS);

                if (lessons > 0) {
                    int diff = max(0, TEACHER_SMALL_DAY - lessons);

                    smallDaySq += diff * diff;
                }
            }

            for (int slot = 0; slot < SLOTS; slot++) {
                if (teacherRoom[teacher][slot] > 0) {
                    rankSum += teacherRoomRank[teacher][slot];
                }
            }

            gapSum.push_back(sumGap);
            teacherFreeTimeGapSq.push_back(gapSq);
            teacherSmallDay.push_back(smallDaySq);
            teacherLessonLimit.push_back(over);
            classroomPriority.push_back(rankSum);
        }

        return json{
            {"unplaced", unplaced},
            {"moves", moves},
            {"total", total},
            {"class", {
                {"equalLessons", equalLessons},
                {"notEqualsLessonsCountOnDay", notEqualsLessonsCountOnDay},
                {"lessonsEmptySlots", lessonsEmptySlots},
                {"daysByHard", daysByHard},
                {"groupBonus", groupBonus},
                {"profileGaps", profileGaps}
            }},
            {"teacher", {
                {"gapSum", gapSum},
                {"teacherFreeTimeGapSq", teacherFreeTimeGapSq},
                {"teacherSmallDay", teacherSmallDay},
                {"teacherLessonLimit", teacherLessonLimit},
                {"classroomPriority", classroomPriority}
            }}
        };
    }
}

namespace tabu {
    bool enabled = true;

    int MAX_LEVEL   = 9;
    int FULL_LEVELS = 5;
    int CALLS_MULT  = 2;

    int MOVE_LEVEL = 8;
    long long MOVE_CALLS = 40;

    long long FORCED_LIMIT = -1;

    struct Unit {
        int cls = 0, slot = 0, subject = 0;

        vector<int> ids, rooms, ranks;
    };

    struct Record {
        bool placed;

        Unit unit;
    };

    vector<Record> journal;

    unordered_set<long long> frozen;
    unordered_set<long long> tabuSet;

    deque<long long> tabuQueue;

    long long calls = 0, maxCalls = 0;

    long long tabuCapacity = 0;
    long long forcedDone = 0;

    inline long long unitKey(int cls, int slot, int subject) {
        return ((long long) cls * SLOTS + slot) * 4096LL + subject;
    }

    void init(int lessonsCount) {
        maxCalls = (long long) CALLS_MULT * max(1, lessonsCount);

        if (FORCED_LIMIT < 0) {
            FORCED_LIMIT = 10LL * max(1, lessonsCount);
        }

        tabuCapacity = (long long) max(1, lessonsCount) * JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        tabuQueue.clear();
        tabuSet.clear();

        journal.clear();
        frozen.clear();

        forcedDone = 0;
    }

    Unit capture(int cls, int slot, int subject) {
        Unit unit;

        unit.cls = cls;
        unit.slot = slot;

        unit.subject = subject;

        for (const edge& connection : graph[cls][slot]) {
            if (connection.value == subject) {
                unit.ids.push_back(connection.id);

                unit.rooms.push_back(teacherRoom[connection.id][slot]);
                unit.ranks.push_back(teacherRoomRank[connection.id][slot]);
            }
        }

        return unit;
    }

    void remove(const Unit& unit) {
        vector<edge>& edges = graph[unit.cls][unit.slot];

        edges.erase(remove_if(edges.begin(), edges.end(), [&](const edge& connection) {
            return connection.value == unit.subject;

        }), edges.end());

        for (int id : unit.ids) {
            graph[id][unit.slot].clear();

            releaseRoom(id, unit.slot);
        }
    }

    void restore(const Unit& unit) {
        for (size_t index = 0; index < unit.ids.size(); index++) {
            int id = unit.ids[index];

            graph[id][unit.slot] = {edge(unit.cls, unit.subject)};
            graph[unit.cls][unit.slot].push_back(edge(id, unit.subject));

            if (unit.rooms[index] > 0) {
                roomOccupant[unit.rooms[index]][unit.slot] = id;

                teacherRoom[id][unit.slot] = unit.rooms[index];
                teacherRoomRank[id][unit.slot] = unit.ranks[index];
            }
        }
    }

    void undo(size_t mark) {
        while (journal.size() > mark) {
            Record record = std::move(journal.back());

            journal.pop_back();

            if (record.placed) {
                remove(record.unit);

                frozen.erase(unitKey(record.unit.cls, record.unit.slot, record.unit.subject));

            } else {
                restore(record.unit);
            }
        }
    }

    Lesson lessonFromUnit(const Unit& unit) {
        return Lesson(unit.cls, DATA->classShiftOffset[unit.cls], unit.ids, unit.subject, classNameByID[unit.cls], subjectNameByID[unit.subject]);
    }

    inline bool free(const Lesson& item, int slot) {
        if (!canPlaceLesson(item.cls, slot, item.subjectID, item.ids)) {
            return false;
        }

        for (int teacherID : item.ids) {
            if (!teacherIsAllowed[teacherID][slot] || occupied(teacherID, slot)) {
                return false;
            }

            if (findRoomForTeacher(teacherID, item.subjectID, slot) == -1) {
                return false;
            }
        }

        return true;
    }

    bool conflicts(const Lesson& item, int slot, vector<Unit>& out) {
        out.clear();

        if (slotBlocked(item.cls, slot)) {
            return false;
        }

        for (int teacherID : item.ids) {
            if (!teacherIsAllowed[teacherID][slot] || teacherShiftConflict(teacherID, slot)) {
                return false;
            }
        }

        auto add = [&](int cls, int subject) -> bool {
            if (subjectLocked(cls, slot, subject)) {
                return false;
            }

            if (frozen.count(unitKey(cls, slot, subject))) {
                return false;
            }

            for (const Unit& existing : out) {
                if (existing.cls == cls && existing.subject == subject) {
                    return true;
                }
            }

            out.push_back(capture(cls, slot, subject));

            return true;
        };

        for (int teacherID : item.ids) {
            if (occupied(teacherID, slot)) {
                const edge& other = graph[teacherID][slot][0];

                if (!add(other.id, other.value)) {
                    return false;
                }
            }
        }

        vector<int> classSubjects;

        for (const edge& connection : graph[item.cls][slot]) {
            classSubjects.push_back(connection.value);
        }

        for (int subject : classSubjects) {
            if (!kempe::pairCompatible(item.cls, item.subjectID, subject)) {
                if (!add(item.cls, subject)) {
                    return false;
                }
            }
        }

        return true;
    }

    struct Candidate {
        int slot, key;

        vector<Unit> units;
    };

    void collect(const Lesson& item, vector<Candidate>& result, bool useTabu) {
        vector<Unit> units;

        for (int slot = item.base; slot < item.base + JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY; slot++) {
            if (useTabu && tabuSet.count(unitKey(item.cls, slot, item.subjectID))) {
                continue;
            }

            if (!conflicts(item, slot, units)) {
                continue;
            }

            result.push_back({slot, (int) units.size() * 4096 + randint(0, 4095), units});
        }

        sort(result.begin(), result.end(), [](const Candidate& a, const Candidate& b) {
            return a.key < b.key;
        });
    }

    bool place(const Lesson& item, int level) {
        if (++calls > maxCalls) {
            return false;
        }

        vector<int> freeSlots;

        for (int slot = item.base; slot < item.base + JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY; slot++) {
            if (free(item, slot)) {
                freeSlots.push_back(slot);
            }
        }

        if (!freeSlots.empty()) {
            int slot = freeSlots[randint(0, freeSlots.size() - 1)];

            placeLesson(item, slot);

            journal.push_back({true, capture(item.cls, slot, item.subjectID)});
            frozen.insert(unitKey(item.cls, slot, item.subjectID));

            return true;
        }

        if (level >= MAX_LEVEL) {
            return false;
        }

        vector<Candidate> candidates;

        collect(item, candidates, false);

        size_t limit = level >= FULL_LEVELS ? min<size_t>(1, candidates.size()) : candidates.size();

        for (size_t index = 0; index < limit; index++) {
            Candidate& candidate = candidates[index];

            size_t mark = journal.size();

            for (const Unit& unit : candidate.units) {
                journal.push_back({false, unit});

                remove(unit);
            }

            if (!free(item, candidate.slot)) {
                undo(mark);

                continue;
            }

            placeLesson(item, candidate.slot);

            journal.push_back({true, capture(item.cls, candidate.slot, item.subjectID)});
            frozen.insert(unitKey(item.cls, candidate.slot, item.subjectID));

            bool ok = true;

            for (const Unit& unit : candidate.units) {
                if (!place(lessonFromUnit(unit), level + 1)) {
                    ok = false;

                    break;
                }
            }

            if (ok) {
                return true;
            }

            undo(mark);

            if (calls >= maxCalls) {
                break;
            }
        }

        return false;
    }

    void add(long long key) {
        if (tabuSet.insert(key).second) {
            tabuQueue.push_back(key);

            while ((long long) tabuQueue.size() > tabuCapacity) {
                tabuSet.erase(tabuQueue.front());

                tabuQueue.pop_front();
            }
        }
    }

    bool force(const Lesson& item, vector<Lesson>& pending) {
        if (forcedDone >= FORCED_LIMIT) {
            return false;
        }

        vector<Candidate> candidates;

        collect(item, candidates, true);

        for (Candidate& candidate : candidates) {
            size_t mark = journal.size();

            for (const Unit& unit : candidate.units) {
                journal.push_back({false, unit});
                remove(unit);
            }

            if (!free(item, candidate.slot)) {
                undo(mark);

                continue;
            }

            placeLesson(item, candidate.slot);

            journal.clear();
            frozen.clear();

            add(unitKey(item.cls, candidate.slot, item.subjectID));

            for (const Unit& unit : candidate.units) {
                pending.push_back(lessonFromUnit(unit));
            }

            forcedDone++;

            return true;
        }

        return false;
    }

    bool emplace(const Lesson& item, vector<Lesson>& pending) {
        calls = 0;

        journal.clear();
        frozen.clear();

        if (place(item, 0)) {
            journal.clear();
            frozen.clear();

            return true;
        }

        undo(0);

        journal.clear();
        frozen.clear();

        return force(item, pending);
    }

    void ejection() {
        const Data& data = *DATA;

        int shift = randint(0, NUMBER_OF_SHIFTS - 1);

        const vector<int>& shiftClasses = data.classesByShift[shift];

        if (shiftClasses.empty()) {
            return;
        }

        int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

        int cls  = shiftClasses[randint(0, shiftClasses.size() - 1)];
        int slot = shift * week + randint(0, week - 1);

        if (!occupied(cls, slot)) {
            return;
        }

        SubjectSet subjects = slotSubjects(cls, slot);

        int subject = subjects.values[randint(0, subjects.size - 1)];

        if (subjectLocked(cls, slot, subject)) {
            return;
        }

        journal.clear();
        frozen.clear();

        Unit original = capture(cls, slot, subject);

        journal.push_back({false, original});
        remove(original);

        int savedLevel = MAX_LEVEL;
        long long savedMaxCalls = maxCalls;

        MAX_LEVEL = MOVE_LEVEL;
        maxCalls  = MOVE_CALLS;
        calls     = 0;

        bool ok = place(lessonFromUnit(original), 0);

        MAX_LEVEL = savedLevel;
        maxCalls  = savedMaxCalls;

        if (!ok) {
            undo(0);

            journal.clear();
            frozen.clear();

            return;
        }

        if (journal.size() == 2 && journal[1].unit.slot == slot) {
            undo(0);

            journal.clear();
            frozen.clear();

            return;
        }

        moves++;

        static vector<int> affectedClasses, affectedTeachers;
        static vector<float> newClassCosts, newTeacherCosts;

        affectedClasses.clear();
        affectedTeachers.clear();

        float rankBefore = 0, rankAfter = 0;

        for (const Record& record : journal) {
            affectedClasses.push_back(record.unit.cls);

            for (int id : record.unit.ids) {
                affectedTeachers.push_back(id);
            }

            for (int rank : record.unit.ranks) {
                (record.placed ? rankAfter : rankBefore) += rank;
            }
        }

        sort(affectedClasses.begin(), affectedClasses.end());
        affectedClasses.erase(unique(affectedClasses.begin(), affectedClasses.end()), affectedClasses.end());

        sort(affectedTeachers.begin(), affectedTeachers.end());
        affectedTeachers.erase(unique(affectedTeachers.begin(), affectedTeachers.end()), affectedTeachers.end());

        float before = Weights::classroomPriority * rankBefore;

        for (int c : affectedClasses) {
            before += classCostCache[c];
        }

        for (int t : affectedTeachers) {
            before += teacherCostCache[t];
        }

        newClassCosts.clear();
        newTeacherCosts.clear();

        float after = Weights::classroomPriority * rankAfter;

        for (int c : affectedClasses) {
            float cost = getClassTotal(c);

            newClassCosts.push_back(cost);

            after += cost;
        }

        for (int t : affectedTeachers) {
            float cost = teacherCost(t);

            newTeacherCosts.push_back(cost);

            after += cost;
        }

        float delta = after - before;

        if (accept(delta, temperature)) {
            total += delta;

            for (size_t i = 0; i < affectedClasses.size(); i++) {
                classCostCache[affectedClasses[i]] = newClassCosts[i];
            }

            for (size_t i = 0; i < affectedTeachers.size(); i++) {
                teacherCostCache[affectedTeachers[i]] = newTeacherCosts[i];
            }

        } else {
            undo(0);
        }

        journal.clear();
        frozen.clear();
    }
}

struct Snapshot {
    vector<vector<vector<edge>>> graph; vector<vector<int>> teacherRoom, teacherRoomRank, roomOccupant; double total = 1e30;
} bestSnapshot;

void saveBest() {
    bestSnapshot.graph = graph;
    bestSnapshot.teacherRoom = teacherRoom;
    bestSnapshot.teacherRoomRank = teacherRoomRank;
    bestSnapshot.roomOccupant = roomOccupant;
    bestSnapshot.total = total;
}

void restoreBest() {
    graph = bestSnapshot.graph;
    teacherRoom = bestSnapshot.teacherRoom;
    teacherRoomRank = bestSnapshot.teacherRoomRank;
    roomOccupant = bestSnapshot.roomOccupant;
    total = bestSnapshot.total;
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);

    bool warnings = false;

    CLI::App app;

    app.add_option("--iterations", iterations);

    string weights = "null";
    app.add_option("--weights", weights);

    string metrics = "null";
    app.add_option("--metrics", metrics);

    app.add_option("--input", input);
    app.add_option("--output", output);

    int print = 1000000;
    app.add_option("--print", print);

    app.add_option("--warnings", warnings);

    app.add_option("--fair", TEACHER_FAIR);

    app.add_option("--seed", SEED);

    app.add_option("--tabu", tabu::enabled);
    app.add_option("--tabu-depth", tabu::MAX_LEVEL);

    int tabuPercent = 5;

    app.add_option("--tabu-move-chance", tabuPercent);
    app.add_option("--tabu-move-depth",  tabu::MOVE_LEVEL);
    app.add_option("--tabu-move-calls",  tabu::MOVE_CALLS);

    int kempePercent = 20;
    int kempeWindowPercent = 50;
    int kempeSmallPercent = 20;

    app.add_option("--kempe-chance", kempePercent);
    app.add_option("--kempe-window", kempeWindowPercent);
    app.add_option("--kempe-small",  kempeSmallPercent);
    app.add_option("--kempe-units",  kempe::MAX_UNITS);

    double start = 0, end = 10.0;
    int cycles = 1;

    app.add_option("--start", start);
    app.add_option("--end", end);

    CLI11_PARSE(app, argc, argv);

    if (weights != "null") {
        ifstream file(weights);

        if (file.is_open()) {
            Weights::init(json::parse(file)["weights"]);

        } else {
            throw runtime_error("Can not open weights");
        }
    }

    #ifdef _WIN32
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
    #endif

    Data& data = getData();

    DATA = &data;

    SUBJECT_MULTI_DAY_THRESHOLD = JOB_WEEK_LENGTH + 1;

    int size = data.teachers.size() + data.classes.size() + 3;

    graph.assign(size, vector<vector<edge>>(SLOTS));

    teacherIsAllowed.assign(size, vector<char>(SLOTS, 0));
    teacherReserve.assign(size, vector<char>(SLOTS, 0));

    const int positionStep = MAX_LESSON_IN_DAY - max(0, SHIFT_CROSSING);

    if ((NUMBER_OF_SHIFTS - 1) * positionStep + MAX_LESSON_IN_DAY > 64) {
        throw runtime_error("too many shift positions for 64-bit mask");
    }

    teacherReserveMask.assign((size_t) size * JOB_WEEK_LENGTH, 0);

    locked.assign(size, vector<SubjectSet>(SLOTS));

    blockedSlots.assign(size, vector<char>(SLOTS, 0));

    for (const Constant& blockedSlot : data.blocked) {
        blockedSlots[blockedSlot.cls][blockedSlot.slot] = 1;
    }

    if (!data.blocked.empty()) {
        cout << "[INFO] blocked empty slots: " << data.blocked.size() << "\n";
    }

    teacherRoom.assign(size, vector<int>(SLOTS, 0));
    teacherRoomRank.assign(size, vector<int>(SLOTS, 0));

    roomOccupant.assign(classroomNameByID.size() + 1, vector<int>(SLOTS, 0));

    bufferSubjects.assign(MAX_LESSON_IN_DAY, SubjectSet());
    bufferCovered.assign(MAX_LESSON_IN_DAY, 0);

    bufferCounter.assign(subjectNameByID.size() + 2, 0);

    bufferTeacherLengths.assign(JOB_WEEK_LENGTH, 0);
    bufferEnds.assign(JOB_WEEK_LENGTH, 0);
    bufferHards.assign(JOB_WEEK_LENGTH, 0);

    for (int index = 0; index < data.teachers.size(); index++) {
        for (int slot : data.free[index]) {
            teacherIsAllowed[index + 1][slot] = true;
        }

        for (int slot : data.reserve[index]) {
            teacherReserve[index + 1][slot] = 1;

            const int week = JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY;

            int shift = slot / week;
            int day = (slot % week) / MAX_LESSON_IN_DAY;
            int lesson = slot % MAX_LESSON_IN_DAY;

            teacherReserveMask[(size_t) (index + 1) * JOB_WEEK_LENGTH + day] |= 1ULL << (shift * positionStep + lesson);
        }
    }

    vector<Lesson> pending;

    for (auto& name : data.classes) {
        json& value = data.lessons[name];

        int cls = IDByClassName[name];
        int base = data.classShiftOffset[cls];

        for (auto lessonEntry : value) {
            vector<int> ids;

            for (auto& teacher : lessonEntry["teachers"]) {
                ids.push_back(IDByTeacherName[teacher]);
            }

            int subjectID = IDBySubjectName[lessonEntry["subject"]];

            for (int hour = 0; hour < lessonEntry["hours"]; hour++) {
                pending.push_back(Lesson{cls, base, ids, subjectID, name, (string) lessonEntry["subject"]});
            }
        }
    }

    int unplaced = 0;

    for (const Constant& constant : data.constants) {
        const string& name = classNameByID[constant.cls];
        const string& subject = subjectNameByID[constant.subjectID];

        int index = -1;

        for (int pos = 0; pos < pending.size(); pos++) {
            if (pending[pos].cls == constant.cls && pending[pos].subjectID == constant.subjectID) {
                index = pos;

                break;
            }
        }

        if (index == -1) {
            cout << "[WARNING] constant " << name << " / " << subject << " skipped, no lesson hours (or no teacher) left for this subject" << "\n";

            continue;
        }

        Lesson item = pending[index];

        if (!canPlaceLesson(constant.cls, constant.slot, constant.subjectID, item.ids)) {
            cout << "[WARNING] constant " << name << " / " << subject << " skipped, slot conflicts with another constant, with the subject crossing rules or with the teacher shift crossing" << "\n";

            continue;
        }

        bool ok = true;

        for (int teacherID : item.ids) {
            if (!teacherIsAllowed[teacherID][constant.slot] || occupied(teacherID, constant.slot)) {
                ok = false;

                break;
            }
        }

        if (!ok) {
            cout << "[WARNING] constant " << name << " / " << subject << " skipped: teacher is busy or unavailable at this slot" << "\n";

            continue;
        }

        for (int teacherID : item.ids) {
            if (findRoomForTeacher(teacherID, item.subjectID, constant.slot) == -1) {
                ok = false;

                break;
            }
        }

        if (!ok) {
            cout << "[WARNING] constant " << name << " / " << subject << " skipped: no available classroom at this slot" << "\n";

            continue;
        }

        pending.erase(pending.begin() + index);

        placeLesson(item, constant.slot);
        locked[constant.cls][constant.slot].insert(constant.subjectID);
    }

    {
        int count = pending.size();

        for (const Constant& constant : data.constants) {
            (void) constant;

            count++;
        }

        tabu::init(count);
    }

    while (!pending.empty()) {
        int best = -1;

        vector<int> bestCandidates;

        for (int index = 0; index < pending.size(); index++) {
            Lesson& item = pending[index];

            vector<int> candidates;

            for (int slot = item.base; slot < item.base + JOB_WEEK_LENGTH * MAX_LESSON_IN_DAY; slot++) {
                if (!canPlaceLesson(item.cls, slot, item.subjectID, item.ids)) {
                    continue;
                }

                bool ok = true;

                for (int teacherID : item.ids) {
                    if (!teacherIsAllowed[teacherID][slot] || occupied(teacherID, slot)) {
                        ok = false;

                        break;
                    }
                }

                if (ok) {
                    for (int teacherID : item.ids) {
                        if (findRoomForTeacher(teacherID, item.subjectID, slot) == -1) {
                            ok = false;

                            break;
                        }
                    }
                }

                if (ok) {
                    candidates.push_back(slot);
                }
            }

            if (best == -1 || candidates.size() < bestCandidates.size()) {
                best = index;

                bestCandidates = candidates;
            }

            if (bestCandidates.empty()) {
                break;
            }
        }

        Lesson item = pending[best];

        pending.erase(pending.begin() + best);

        if (bestCandidates.empty()) {
            if (tabu::enabled && tabu::emplace(item, pending)) {
                continue;
            }

            cout << "[WARNING] no common free slot for " << item.className << " / " << item.subjectName << "\n";

            unplaced++;

            continue;
        }

        int slot = bestCandidates[randint(0, bestCandidates.size() - 1)];

        placeLesson(item, slot);
    }

    if (unplaced > 0) {
        cout << "[HINT] " << unplaced << " lesson(s) could not be placed during initial construction" << "\n";
        cout << "[HINT] " << "increase the maximum number of lessons per day (and the shift crossing as well) in the settings tab" << "\n";
    }

    if (warnings) {
        return 0;
    }

    const int firstClass = data.teachers.size() + 1;
    const int lastClass = data.teachers.size() + data.classes.size();

    classCostCache.assign(size, 0);
    teacherCostCache.assign(size, 0);

    auto recomputeAll = [&]() {
        total = 0;

        for (int cls = firstClass; cls <= lastClass; cls++) {
            classCostCache[cls] = getClassTotal(cls);

            total += classCostCache[cls];
        }

        for (int teacherID = 1; teacherID <= (int) data.teachers.size(); teacherID++) {
            teacherCostCache[teacherID] = teacherCost(teacherID);

            total += teacherCostCache[teacherID] + Functions::classroomPriority(teacherID);
        }
    };

    recomputeAll();

    auto state = [&](int step) {
        ostringstream stream;

        stream << "[PRINT]" << " ";
        stream << step << " " << temperature << " " << total;

        string prefix = stream.str();

        cout << prefix;

        int len = prefix.size();

        if (len < 40) {
            cout << string(40 - len, ' ');
        }

        cout << "| ";

        ostringstream points;

        points << std::fixed << std::setprecision(0);

        for (float point : getPrintPoint()) {
            points << point << " ";
        }

        cout << points.str() << endl;
    };

    auto step = [&]() {
        int type;

        if (tabu::enabled && tabuPercent > 0 && randint(1, 100) <= tabuPercent) {
            type = 7;

        } else if (kempePercent > 0 && randint(1, 100) <= kempePercent) {
            if (randint(1, 100) <= kempeSmallPercent) {
                type = 6;

            } else {
                type = randint(1, 100) <= kempeWindowPercent ? 5 : 4;
            }

        } else {
            type = randint(0, data.classroomsEnable ? 3 : 2);
        }

        switch (type) {
            case 0: move::intraClassSlotSwap(); break;
            case 1: move::interClassSlotSwap(); break;
            case 2: move::subjectOfClassSwap(); break;
            case 3: move::classroomReplacing(); break;

            case 4: move::kempeChainRandom(); break;
            case 5: move::kempeChainTeacher(); break;
            case 6: move::kempeChainTeacherSmallDay(); break;

            case 7: tabu::ejection(); break;
        }
    };

    if (start <= 0) {
        temperature = 100;

        calibrating = true;

        int warm = min(iterations / 20, 200000);

        for (int index = 0; index < warm; index++) {
            step();
        }

        calibrating = false;

        double average = calibrate ? calibrateSum / calibrate : 100.0;

        start = max(10.0, average / 1.2);

        recomputeAll();
    }

    saveBest();

    cycles = max(1, cycles);

    int per = max(1, iterations / cycles);

    iteration = 0;

    for (int cycle = 0; cycle < cycles; cycle++) {
        double t0 = max(start * pow(0.5, cycle), end * 5);
        double cool = pow(end / t0, 1.0 / per);

        temperature = t0;

        for (int index = 0; index < per; index++, iteration++) {
            temperature *= cool;

            if ((iteration + 1) % print == 0) {
                if (iteration + 1 == print) {
                    state(0);
                }

                state(iteration + 1);
            }

            step();
        }

        recomputeAll();

        if (total < bestSnapshot.total) {
            saveBest();
        }
    }

    if (bestSnapshot.total < total) {
        restoreBest();
    }

    cout << moves << " " << total << endl;

    if (output != "null") {
        std::ofstream file(output);

        file << std::setw(4) << save() << std::endl;
        file.close();
    }

    if (metrics != "null") {
        ofstream(metrics) << metrics::collect(unplaced).dump();
    }

    return 0;
}
