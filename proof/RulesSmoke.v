(* Synthetic regression for vm_compute. Input/output offsets differ by
   one cell, so exactly one side of the splice uses a rotated unit. *)
From Coq Require Import List.
Import ListNotations.
Require Import Rules.

Module Smoke.
Definition tick : TM := fun s b =>
  match s, b with
  | 0, false => Some (1,true,R)
  | 1, true  => Some (0,false,R)
  | 0, true  => Some (2,false,L)
  | 2, false => Some (3,true,L)
  | 3, x     => Some (3,x,L)
  | _, _     => None
  end.

Definition u := [false;true].
Definition tailbit := [true].
Definition rr j := rule 0 [] 3 j 3 [true] 2.
Definition hs := [[(0,3)];[(1,3)];[(0,3)];[(1,3)];[(0,3)];[(1,3)];[(0,2)]].
Definition cc := from_histories u tailbit (rr 1) 0 1 hs.

Example rotated : check_rule tick u tailbit (rr 1) cc = true.
Proof. vm_compute. reflexivity. Qed.

Example all_k k :
  Walk tick [] 0 (copies (3+k) u ++ [true])
            3 ([true] ++ copies (2+k) u ++ [true;false]) (13+k*4).
Proof. exact (check_rule_exact tick u tailbit (rr 1) cc rotated k). Qed.

Example limits :
  map (fun j => check_rule tick u tailbit (rr j) cc) [0;1;2;3;4;5;6;7;8] =
  [false;true;true;true;false;false;false;false;false].
Proof. vm_compute. reflexivity. Qed.

Example reject :
  let bad := from_histories u tailbit (rr 1) 0 1 in
  let alter := col false true [(0,3)] 1 :: tl (cells cc) in
  map (check_rule tick u tailbit (rr 1))
    [cert 0 1 alter; cert 1 1 (cells cc); bad (tl hs);
     bad ([(0,3)] :: [(1,4)] :: skipn 2 hs);
     bad ([(0,3)] :: [(1,4)] :: [(0,3)] :: [(1,4)] :: skipn 4 hs)]
  = repeat false 5.
Proof. vm_compute. reflexivity. Qed.

Print Assumptions all_k.
End Smoke.
