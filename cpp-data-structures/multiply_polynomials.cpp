#include <iostream>
#include <chrono>
using namespace std;
using namespace chrono;

struct Node {
    int coef;       // 係數
    int exp;        // 次方
    Node* next;     //指向下一個節點
};


Node* createHead() {   //建立Headnode
    Node* head = new Node;  //動態配置Node
    head->coef = 0;         //沒有任何係數，head 是假的節點，不是多項式的項目
    head->exp  = -1;   // head node exp 給 -1確保head不會被誤判成有效項目
    head->next = head;   //指回自己，空的
    return head;
}

void insertTerm(Node* head, int coef, int exp) { //函式宣告，把exp跟coef插入
    if (coef == 0) return; //插入係數為0，忽略

    Node* prev = head; //指向開頭，前一個節點
    Node* curr = head->next;//目前節點

    while (curr != head && curr->exp > exp) {  // 找插入位置（目前節點比要插入的節點大）
        prev = curr; //目前記錄起來當前一個位置
        curr = curr->next; //往下個節點走
    }

    // exp 相同的話合併
    if (curr != head && curr->exp == exp) { //次方相同
        curr->coef += coef; //係數相加
        if (curr->coef == 0) {  // 係數變 0  刪除
            prev->next = curr->next; //跳過中間
            delete curr; //刪除節點
        }
        return;//刪除後結束函式
    }
    Node* newNode = new Node; //插入新節點
    newNode->coef = coef;//設定係數
    newNode->exp  = exp;//設定次方
    newNode->next = curr;//下一個節點為curr
    prev->next = newNode;//prev指向newNode
}

Node* readPoly() { //讀入多項式
    int n, coef, exp;//宣告項數、係數、次方
    cout << "請輸入多項式的項數: ";
    cin >> n;

    Node* head = createHead();

    cout << "請依序輸入 coef exp:\n";
    for (int i = 0; i < n; i++) { //讀取n個係數跟次方
        cin >> coef >> exp;
        insertTerm(head, coef, exp);//插入節點
    }
    return head;//回傳建立完成的多項式head
}
Node* multiply(Node* A, Node* B) { //宣告乘法函式
    Node* C = createHead(); //建立C的Head節點
    for (Node* a = A->next; a != A; a = a->next) { //走遍A的多項式的每一項
        for (Node* b = B->next; b != B; b = b->next) {// 走遍B的多項式的每一項
            int coef = a->coef * b->coef; //AB係數相乘
            int exp  = a->exp + b->exp;//AB次方相加
            insertTerm(C, coef, exp);//插入C
        }
    }
    return C;
}

void printPoly(Node* head) { //定義列印多項式的函式
    Node* curr = head->next; //從第一個實際項目開始
    if (curr == head) { //head的下一個是head
        cout << "0\n"; //印出0
        return;
    }
    bool first = true; //用first控制是否在項目前加+號
    while (curr != head) { 
        if (!first) cout << " + ";//不是第一項要加+號
        cout << curr->coef << "x^" << curr->exp;
        first = false;//印過第一項後，first設為false
        curr = curr->next;//下一個節點
    }
    cout << endl;
}

int main() {
    cout << "=== 多項式相乘（Circular Linked List）===\n";

    cout << "\n=== 輸入第一個多項式 ===\n";
    Node* A = readPoly();

    cout << "\n=== 輸入第二個多項式 ===\n";
    Node* B = readPoly();

    cout << "\nA(x) = ";
    printPoly(A);
    cout << "B(x) = ";
    printPoly(B);

    auto start = high_resolution_clock::now();
    Node* C = multiply(A, B);
    auto end = high_resolution_clock::now();

    auto us = duration_cast<microseconds>(end - start).count();

    cout << "\nA(x) × B(x) = ";
    printPoly(C);

    cout << "\n=== multiply() 花費時間: " << us << " us ===\n";

    return 0;
}