# C++ 字串、陣列與鏈結串列

每支程式獨立編譯，例如 `g++ -std=c++17 align_full_names.cpp -o names`。

| 程式 | 功能 | 輸入方式 |
| --- | --- | --- |
| [依末字元排序，malloc 版](sort_by_last_character_malloc.cpp) | 用 malloc 和 free 管理字串陣列 | 筆數、最大長度，再輸入不含空格的字串 |
| [依末字元排序，new 版](sort_by_last_character_new.cpp) | 用 new[] 和 delete[] 管理字串陣列 | 同上 |
| [姓名對齊](align_full_names.cpp) | 在左側補空格，對齊每行第一個空格 | 先輸入筆數，再逐行輸入含空格的姓名 |
| [動態陣列與運算子多載](dynamic_array_operators.cpp) | 複製陣列後修改副本，展示兩份資料的差異 | 直接執行 |
| [多項式乘法](multiply_polynomials.cpp) | 用循環鏈結串列儲存各項，輸出乘積和運算時間 | 依序輸入兩個多項式的項數及各項係數、指數 |
