<?php
/**
 * Legacy relay-state endpoint: a nonempty POST selects relays and concatenates
 * id/status fields. There is no ORDER BY or stable serialization; the old ESP32
 * parses fixed character positions. This is not the future Go API contract.
 */
  include 'database.php';
  
  if (!empty($_POST)) {
    
        
    $sql = "SELECT * FROM relays ";
    $result = mysqli_query($conn,$sql);
    $resultCheck = mysqli_num_rows($result);

    if($resultCheck >0){
        while($row = mysqli_fetch_assoc($result)){
           echo "id:".$row['id']; 
           echo "status:".$row['status']; 
        }
    }

    
  }
?>